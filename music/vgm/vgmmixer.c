#include <stdio.h>
#include <math.h>
#include <fcntl.h>
#include <signal.h>
#ifdef TEK4404
#include <sys/sgtty.h>
#include "/tek/mathstuff/mathf.h"
#else
#define EGetTime(A) 0
#define pause() 0
typedef union
{
    float fv;
    int iv;
} real;
#define itof(A) ((float)A)
#define addf(A,B) (A+B)
#define subf(A,B) (A-B)
#define mulf(A,B) (A*B)
#define divf(A,B) (A/B)
#endif

#include "vgmmixer.h"

#define USE_30HZ
static FILE* serial;
#define NORMTEXT "\033[0m"
#define REDTEXT "\033[0;91m"
#define GREENTEXT "\033[92;1m"
#define YELLOWTEXT "\033[93;1m"
#define BLUETEXT "\033[94;1m"
#define MAGENTATEXT "\033[95;1m"
#define WHITETEXT "\033[1;97m"


#define SAMPLES_PER_TICK (735)

long TEK_CLOCK = 3150000;

struct sn7_state hw_cache;
int sound_fd;

static FILE *mixerlogging = NULL;

extern char *malloc();
extern long lseek();

long read_le32(p)
char *p;
{
    long b0, b1, b2, b3;
    b0 = p[0] & 0xff;
    b1 = p[1] & 0xff;
    b2 = p[2] & 0xff;
    b3 = p[3] & 0xff;
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

sn7_state_init(s, default_vol)
struct sn7_state *s;
int default_vol;
{
    int i;
    for (i = 0; i < 3; i++) s->raw_freq[i] = 0;
    s->noise_ctrl = 0;
    for (i = 0; i < 4; i++) s->vol[i] = default_vol;
    s->latched_reg = 0;
}

/* Store raw unscaled 10-bit VGM period so 1-byte pitch slides also scale */
sn7_parse_byte(s, data)
struct sn7_state *s;
int data;
{
    int ch, is_vol;

    data &= 0xff;
    if (data & 0x80) {
        s->latched_reg = (data >> 4) & 0x07;
        ch = s->latched_reg >> 1;
        is_vol = s->latched_reg & 0x01;

        if (is_vol) {
            s->vol[ch] = data & 0x0f;
        } else if (ch < 3) {
            s->raw_freq[ch] = (s->raw_freq[ch] & 0x3f0) | (data & 0x0f);
        } else {
            s->noise_ctrl = data & 0x07;
        }
    } else {
        ch = s->latched_reg >> 1;
        if (!(s->latched_reg & 0x01) && ch < 3) {
            s->raw_freq[ch] = (s->raw_freq[ch] & 0x00f) | ((data & 0x3f) << 4);
        }
    }
}

#ifdef TEK4404
/* any param passing of float will be converted to double, so pretend they are int.. */
int fasterlog2(x)
real x;
{
    static float c1 = 1.1920928955078125e-7;
    static float c2 = 126.94269504;

    return subf(mulf(itof(x.iv), *(int *)&c1), *(int*)&c2);
}
#endif

int sn7_to_midi(divider, clock_hz)
unsigned int divider, clock_hz;
{
#ifdef TEK4404
    static float twelve = 12.0 * 1.442695040888;
    static float fourforty = 440.0;

    /* K&R does not support float ops (only double) */
    real freq;
    if (divider == 0) divider = 1;
    freq.iv = divf(itof(clock_hz), itof(divider << 5));
    return 69 + ftoir(mulf(*(int*)&twelve, fasterlog2(divf(freq.iv, *(int*)&fourforty)) ));
#else
    float freq;
    if (divider == 0) divider = 1;
    freq = (float)clock_hz / (float)(divider << 5);
    return 69 + (int)(12.0 * (float)log(freq / 440.0) * 1.442695040888 + 0.5);
#endif
}

char names[] = "CCDDEFFGGAAB";
char sharp[] = "-#-#--#-#-#-";
char* midi_symbol(result, midi)
char* result;
int midi;
{
    short n = midi % 12;
    short oct = midi / 12 - 1;

    /* expect octave 0-9 */
    if (oct < 10)
    {
        result[0] = names[n];
        result[1] = sharp[n];
        result[2] = '0' + oct;
    }
    else
    {
        result[0] = result[1] = result[2] = '.';
    }
    return result;
}


unsigned int scale_freq(raw, vgm_clock)
unsigned int raw;
unsigned long vgm_clock;
{
    long scaled;
    if (raw == 0 || vgm_clock <= 0 || vgm_clock == TEK_CLOCK) {
        return raw;
    }
    scaled = ((unsigned long)raw * 3150000) / vgm_clock;
    if (scaled > 0x3ff) scaled = 0x3ff;
    if (scaled < 1) scaled = 1;

    return (unsigned int)scaled;
}

int vgm_load(v, filename, loop_flag)
struct vgm_stream *v;
char *filename;
int loop_flag;
{
    int fd, n;
    long size, data_offset, loop_offset;

    v->active = 0;
#ifdef TEK4404
    fd = open(filename, O_RDONLY );
#else
    fd = open(filename, O_RDONLY | _O_BINARY);
#endif
    if (fd < 0) return -1;

    size = lseek(fd, 0L, 2);
    lseek(fd, 0L, 0);

    if (size <= 0x40) {
        printf("File size too small: %s\n", filename);
        close(fd);
        return -1;
    }

    v->buf = malloc((unsigned int)size);
    v->endbuf = v->buf + size;
    if (v->buf == 0) {
        close(fd);
        return -1;
    }

    n = read(fd, v->buf, (int)size);
    close(fd);
    if (n != (int)size) return -1;

    if (v->buf[0] != 'V' || v->buf[1] != 'g' || v->buf[2] != 'm' || v->buf[3] != ' ') {
        printf("Invalid VGM header (is it gzipped .vgz?)\n");
        return -1;
    }

    printf("vgm_load: version 1.%x\n", v->buf[8]);

    n = read_le32(v->buf + 0x24);
    printf("vgm_load: rate: %d Hz\n", n);

    printf("vgm_load: flag: %02.2x \n", v->buf[0x2b]);

    v->clock_hz = read_le32(v->buf + 0x0c) & 0x3fffffff;    /* drop top 2bits */
    printf("vgm_load: freq: %d Hz\n", v->clock_hz);
    if (v->clock_hz == 0) v->clock_hz = 3579545L;

    data_offset = read_le32(v->buf + 0x34);
    printf("vgm_load: data offset: 0x%4.4x\n", data_offset);
    v->pos = (data_offset == 0) ? 0x40L : (0x34L + data_offset);

    loop_offset = read_le32(v->buf + 0x1c);
    printf("vgm_load: loop offset: 0x%4.4x\n", loop_offset);
    v->loop_pos = (loop_offset > 0) ? (0x1cL + loop_offset) : v->pos;

    v->sample_acc = 0L;
    v->loop = loop_flag;
    v->active = 1;
    sn7_state_init(&v->state, 0x0f);
    return 0;
}

void vgm_init(v)
struct vgm_stream* v;
{
    v->buf = NULL;
    v->active = 0;
    sn7_state_init(&v->state, 0x0f);
}

void vgm_tick_stream(v)
struct vgm_stream *v;
{
    short cmd;
    long wait_samples, skip_len;
    register unsigned char *crp;
    register unsigned char* endrp;

    if (!v->active) return;

    crp = v->buf + v->pos;
    endrp = v->endbuf;

    while (v->sample_acc < SAMPLES_PER_TICK && crp < endrp) {
        cmd = *crp++;
        if (cmd == 0x50) {
            sn7_parse_byte(&v->state, *crp++);
        } else 
        if (cmd == 0x61) {
            wait_samples = (*crp++);
            wait_samples |= ((*crp++) << 8);
            v->sample_acc += wait_samples;
        } 
        else 
        if (cmd == 0x62) {
            v->sample_acc += 735;
        } 
        else 
        if (cmd == 0x63) {
            v->sample_acc += 882;
        } 
        else 
        if ((cmd & 0xf0) == 0x70) {
            v->sample_acc += ((cmd & 0x0f) + 1);
        } 
        else 
        if (cmd == 0x66) {
            if (v->loop) {
                crp = v->buf + v->loop_pos;
                if (mixerlogging) fprintf(mixerlogging, "loop taken\n");
            } else {
                v->active = 0;
                sn7_state_init(&v->state, 0x0f);
                break;
            }
        }
        else 
        if (cmd == 0x67) {
            /* Data block: 0x67 0x66 [type] [4-byte size] [data...] */
            skip_len = read_le32(crp + 2);
            crp += 6 + skip_len;
        } 
        else 
        if (cmd >= 0x30 && cmd <= 0x4f) {
            crp += 1; /* 1-operand commands (e.g., 0x4F GG stereo) */
        } 
        else 
        if (cmd >= 0x51 && cmd <= 0xbf) {
            crp += 2; /* 2-operand commands (other sound chips) */
        } 
        else 
        if (cmd >= 0xc0 && cmd <= 0xdf) {
            crp += 3; /* 3-operand commands */
        } 
        else 
        if (cmd >= 0xe0 && cmd <= 0xff) {
            crp += 4; /* 4-operand commands */
        }
        else
        {
            fprintf(stderr, "UNHANDLED: 0x%2.2x\n", cmd);
        }
    }
    v->pos = crp - v->buf;
    v->sample_acc -= SAMPLES_PER_TICK;
}

flush_packet(pkt, pktlen)
unsigned char* pkt;
short pktlen;
{

    /* never emit a 0-byte packet; we need to maintain timing, so send a NULLop */
    if (pktlen == 1)
        pkt[pktlen++] = 0x90 | (hw_cache.vol[0] & 0x0f);

    pkt[0] = (unsigned char)(pktlen - 1);

    /* hold time */
    pkt[pktlen++] = 1;
    write(sound_fd, pkt, pktlen);
}

char hexdigit[] = "0123456789ABCDEF";
char statusline[] = "A-1:0X  B-1:0X  C-1:0X  NN:0X\n";
int mix_and_emit_frame(bgm, sfx)
struct vgm_stream *bgm;
struct vgm_stream *sfx;
{
    struct sn7_state out;
    short used_hw[3];
    unsigned char delta[32];
    short d_idx, ch, c, target;

    /* reserve space for length byte */
    d_idx = 1;

    /* rescale frequencies and mark used channels */
    for (ch = 0; ch < 3; ch++) {
        used_hw[ch] = 0;
        out.raw_freq[ch] = scale_freq(bgm->state.raw_freq[ch], bgm->clock_hz);
        out.vol[ch] = 4 + (bgm->state.vol[ch] >> 1) + (bgm->state.vol[ch] >> 2);   /* 75% VOL */

        if (bgm->state.vol[ch] < 0x0f) used_hw[ch] = 1;
    }

    /* find slots for any sfx voice being used */
    for (ch = 0; ch < 3; ch++) {
        if (sfx->state.vol[ch] < 0x0f) {

            /* this seems broken */
            target = -1;
            if (!used_hw[ch]) {
                target = ch;
            } else {
                for (c = 0; c < 3; c++) {
                    if (!used_hw[c]) { target = c; break; }
                }
            }
            /* couldn't find free, so steal it */
            if (target == -1) target = ch;

            out.raw_freq[target] = scale_freq(sfx->state.raw_freq[ch], sfx->clock_hz);
            out.vol[target]  = sfx->state.vol[ch];
            used_hw[target]  = 1;
        }
    }

    /* sfx always gets noise channel */
    if (sfx->state.vol[3] < 0x0f) {
        out.noise_ctrl = sfx->state.noise_ctrl;
        out.vol[3]     = sfx->state.vol[3];
    } else {
        out.noise_ctrl = bgm->state.noise_ctrl;
        out.vol[3] = 4 + (bgm->state.vol[3] >> 1) + (bgm->state.vol[3] >> 2);   /* 75% VOL */
    }
    
    /* encode into packet of deltas */
    for (ch = 0; ch < 3; ch++) {
        if (out.raw_freq[ch] != hw_cache.raw_freq[ch]) {
            delta[d_idx++] = (char)(0x80 | (ch << 5) | (out.raw_freq[ch] & 0x0f));
            delta[d_idx++] = (char)((out.raw_freq[ch] >> 4) & 0x3f);
            hw_cache.raw_freq[ch] = out.raw_freq[ch];

            midi_symbol(statusline + ch * 8, sn7_to_midi(out.raw_freq[ch], bgm->clock_hz));
        }
        else
        {
            statusline[ch * 8 + 0] = '.';
            statusline[ch * 8 + 1] = '.';
            statusline[ch * 8 + 2] = '.';
        }

        if (out.vol[ch] != hw_cache.vol[ch]) {
            delta[d_idx++] = (char)(0x90 | (ch << 5) | (out.vol[ch] & 0x0f));
            hw_cache.vol[ch] = out.vol[ch];

            statusline[ch * 8 + 4 + 0] = '0';
            statusline[ch * 8 + 4 + 1] = hexdigit[out.vol[ch]];
        }
        else
        {
            statusline[ch * 8 + 4 + 0] = '.';
            statusline[ch * 8 + 4 + 1] = '.';
        }
    }

    if (out.noise_ctrl != hw_cache.noise_ctrl) {
        delta[d_idx++] = (char)(0xe0 | (out.noise_ctrl & 0x07));
        hw_cache.noise_ctrl = out.noise_ctrl;
        statusline[3 * 8 + 0] = hexdigit[out.noise_ctrl >> 4];
        statusline[3 * 8 + 1] = hexdigit[out.noise_ctrl & 15];

        if ((out.noise_ctrl & 3) == 3) 
            c = out.raw_freq[2];
        else
            c = TEK_CLOCK >> (9 << (out.noise_ctrl & 3));
        midi_symbol(statusline + 3 * 8, sn7_to_midi(c, bgm->clock_hz));
    }
    else
    {
        statusline[3 * 8 + 0] = '.';
        statusline[3 * 8 + 1] = '.';
        statusline[3 * 8 + 2] = '.';
    }

    if (out.vol[3] != hw_cache.vol[3]) {
        delta[d_idx++] = (char)(0xf0 | (out.vol[3] & 0x0f));
        hw_cache.vol[3] = out.vol[3];

        statusline[3 * 8 + 3] = hexdigit[out.vol[3] >> 4];
        statusline[3 * 8 + 4] = hexdigit[out.vol[3] & 15];
    }
    else
    {
        statusline[3 * 8 + 3] = '.';
        statusline[3 * 8 + 4] = '.';
    }

    if (d_idx > 1)
    {
        if (mixerlogging) printf(statusline);
    }

    flush_packet(delta, d_idx);

    return d_idx;
}

void vgm_retrigger(v)
struct vgm_stream* v;
{
    long data_offset;

    if (v->buf == 0) return;
    data_offset = read_le32(v->buf + 0x34);
    v->pos = (data_offset == 0) ? 0x40L : (0x34L + data_offset);
    v->sample_acc = 0;
    v->active = 1;
    sn7_state_init(&v->state, 0x0f);
}

void silence_psg()
{
    char mute_pkt[6];
    mute_pkt[0] = 4;
    mute_pkt[1] = (char)0x9f;
    mute_pkt[2] = (char)0xbf;
    mute_pkt[3] = (char)0xdf;
    mute_pkt[4] = (char)0xff;
    mute_pkt[5] = 1;
    if (sound_fd >= 0) write(sound_fd, mute_pkt, 6);
}

void set_sound_tempo(divisor)
int divisor;
{
    char tempo_pkt[3];
    tempo_pkt[0] = 0;               /* 0 PSG bytes = control command */
    tempo_pkt[1] = 0;               /* Subcommand 0: set tick divisor */
    tempo_pkt[2] = (char)divisor;   /* 1 = 60Hz VBlank rate */
    write(sound_fd, tempo_pkt, 3);
}

int vgm_mixer_init(fd, tempo)
int fd,tempo;
{
    sound_fd = fd;
    set_sound_tempo(tempo);

    sn7_state_init(&hw_cache, 0xff);
    hw_cache.noise_ctrl = 0xff;

    return 0;
}

#ifdef TESTING
/* something to rate limit our while loop */
static int vgmalarmtime = 0;
static int sh_timer(sig)
int sig;
{
#ifdef USE_30HZ
    vgmalarmtime += 533; /* 33.3125 ms */
#else
    vgmalarmtime += 266; /* 16.625 ms */
#endif

#ifdef TEK4404
    signal(sig, sh_timer);
    ESetAlarm((vgmalarmtime >> 4) & 0x7ffffff);
#endif
}

main(argc, argv)
int argc;
char **argv;
{
    struct vgm_stream bgm, sfx[4], *currsfx;
    int fdtty, ret, i, ispaused = 0;
    int tempo = 1;
    int looptime = 0;
    int loopcount = 0;
    int loopbytes = 0;

#ifdef TEK4404
    struct sgttyb orig_term_settings, new_term_settings;

    /* read keyboard */
    fdtty = open(ttyname(fileno(stdin)), O_RDWR);
    ret = gtty(fdtty, &orig_term_settings);
    new_term_settings = orig_term_settings;
    new_term_settings.sg_flag |= CBREAK;
    new_term_settings.sg_flag &= ~ECHO;
    stty(fdtty, &new_term_settings);

    signal(SIGMILLI, sh_timer);
    ESetSignal();
    vgmalarmtime = (EGetTime() + 250) << 4;
    ESetAlarm((vgmalarmtime >> 4) & 0x7fffffff);

    pffinit();

#endif

    serial = fopen("/dev/comm", "w");


    vgm_init(&bgm);
    vgm_init(&sfx[0]);
    vgm_init(&sfx[1]);
    vgm_init(&sfx[2]);
    vgm_init(&sfx[3]);

    currsfx = sfx;
    mixerlogging = NULL;
    for (i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "-v"))
        {
            mixerlogging = stdout;
        }
        else
        if (!strcmp(argv[i], "-vcomm"))
        {
            mixerlogging = serial;
        }
        else
        if (!strcmp(argv[i], "-s")) /* running at 2x speed */
        {
            TEK_CLOCK *= 2;
        }
        else
        if (!strcmp(argv[i], "-t")) /* tempo */
        {
            i++;
            tempo = atoi(argv[i]);
        }
        else
        if (bgm.buf == 0)
        {
            /* background music */
            printf("background: %s\n", argv[i]);
            if (vgm_load(&bgm, argv[i], 1) < 0) 
            {
                close(sound_fd);
                exit(1);
            }
        }
        else
        if (currsfx->buf == 0)
        {
            /* optional sfx */
            printf("sfx: %s\n", argv[i]);
            if (vgm_load(currsfx, argv[i], 0) < 0)
            {
                close(sound_fd);
                exit(1);
            }
            /* turn off */
            currsfx->active = 0;
            currsfx++;
        }
    }


#ifdef TEK4404
    i = open("/dev/sound", 1);
#else
    i = open("NUL", 1);
#endif
    vgm_mixer_init(i, tempo);
    currsfx = &sfx[0];

    while (bgm.active)
    {
#ifdef TEK4404
        gtty(fdtty, &new_term_settings);
        if (new_term_settings.sg_speed & INCHR)
        {
            char inputbuffer[8];
            ret = read(fdtty, inputbuffer, sizeof(inputbuffer));
            if (inputbuffer[0] == ' ')
            {
                ispaused = !ispaused;
                printf("average %dms\n", looptime / loopcount);
                printf("average %d bytes (%d total)\n", loopbytes / loopcount, loopbytes);
            }
            else
            if (inputbuffer[0] == 'd')
            {
                int start, finish;

                printf("DELAYING\n");

                /* 50ms delay */
                start = EGetTime() + 50;
                while (start > EGetTime());
            }
            else
            if (inputbuffer[0] == '1')
            {
                printf("SFX#0\n");
                currsfx = &sfx[0];
                vgm_retrigger(currsfx);
            }
            else
            if (inputbuffer[0] == '2')
            {
                printf("SFX#1\n");
                currsfx = &sfx[1];
                vgm_retrigger(currsfx);
            }
            else
            if (inputbuffer[0] == '3')
            {
                printf("SFX#2\n");
                currsfx = &sfx[2];
                vgm_retrigger(currsfx);
            }
        }
#endif
        if (ispaused)
        {

        }
        else
        {
            int start, finish;

            start = EGetTime();
                /* call twice */
                vgm_tick_stream(&bgm);
                vgm_tick_stream(currsfx);
                loopbytes += mix_and_emit_frame(&bgm, currsfx);
#ifdef USE_30HZ
                vgm_tick_stream(&bgm);
                vgm_tick_stream(currsfx);
                loopbytes += mix_and_emit_frame(&bgm, currsfx);
#endif
            finish = EGetTime();
            looptime += (finish - start);
            loopcount++;
        }

        /* wait on 33ms alarm */
        pause();
    }

    silence_psg();
    close(sound_fd);
    return 0;
}
#endif
