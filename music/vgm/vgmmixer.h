

struct sn7_state {
    unsigned int raw_freq[3];
    int noise_ctrl;
    int vol[4];
    int latched_reg;
};

struct vgm_stream {
    char* buf;
    long len;
    long pos;
    long loop_pos;
    long sample_acc;
    long clock_hz;
    struct sn7_state state;
    int active;
    int loop;
};

extern int logging;

extern int vgm_mixer_init();
extern void vgm_init();
extern int vgm_load();
extern void vgm_tick_stream();
extern void mix_and_emit_frame();
extern void vgm_retrigger();
extern void silence_psg();

