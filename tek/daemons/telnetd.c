#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <sys/fcntl.h>
#include <sys/pty.h>
#include <sys/sgtty.h>
#include <sys/stat.h>
#include <signal.h>

#include <net/telnet.h>
#include <net/select.h>
#include <net/inet.h>
#include <net/nerrno.h>

#ifdef TEK4404
#ifndef __GNUC__
#info telnetd
#info Version 1.4
#tstmp
#endif

#include <net/in.h>
#include <net/socket.h>

#include "fdset.h"

typedef int socklen_t;

socketopt opt;
char *telnetprocess[] = {"/etc/login", NULL};
char *shellprocess[] = {"/tek/bin/ash", NULL};

char *envp[] = {
	"PATH=/bin:/bin/UNIXtools:/tek/bin", 
	"TERM=4404", 
	"TERMCAP=/etc/termcap",
	NULL
};

#else

extern int open();
extern int wait();
extern int kill();

extern int system_control();  /* arg=1 detach controlling terminal,  arg=2 makes pty controlling terminal.. */

// clashes with Uniflex, so use MacOS constants
#define F_GETFL         3               /* get file status flags */
#define F_SETFL         4               /* set file status flags */
#define O_NONBLOCK      0x00000004      /* no delay */
extern int fcntl();
int blocking(int fd)
{
 	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
}
int nonblocking(int fd)
{
 	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

#define in_sockaddr sockaddr_in
#define  IPO_TELNET    23
char *telnetprocess[] = {"sh", NULL};
char *shellprocess[] = {"sh", NULL};

#include "uniflexshim.h"

#endif

/*

native: cc +v telnetd.c +l=netlib

clang: cc -std=c89 -Wno-extra-tokens -DB42 -Itek_include -o telnetd telnetd.c 

*/

#define USE_PACKETMODExx
#define DEBUGxx
#define DEBUGCONSOLExx
/***********************************/

#define CTRL(C) (C - 'A' + 1)

/* States */

#define STATE_NORMAL 0
#define STATE_IAC    1
#define STATE_OPT    2
#define STATE_SB     3
#define STATE_OPTDAT 4
#define STATE_SE     5


/* Telnet options NOT defined by Tek4404 headers */

#define TELOPT_TERMINAL_TYPE       24  /* Terminal Type (RFC1091) */
#define TELOPT_NAWS                31  /* Negotiate About Window Size (RFC1073) */
#define TELOPT_TERMINAL_SPEED      32  /* Terminal Speed (RFC1079) */
#define TELOPT_TOGGLE_FLOW_CONTROL 33  /* Remote Flow Control (RFC1372) */
#define TELOPT_LINEMODE            34  /* Linemode (RFC1184) */
#define TELOPT_AUTHENTICATION      37  /* Authentication (RFC1416) */

/* Globals */

#define STOPPED 0
#define RUNNING 1

char hexascii[] = "0123456789ABCDEF";

/* Uniflex maps \n to \r..  so we have to insert at runtime */
char copyright[] = "Telnet Server Version 1.3 Copyright (C) 2024 By Adam Billyard\015\012";
char welcomemotd[] = "Welcome to Tektronix 4404 Uniflex\015\012\015\012";
char linefeed[] = "\012";

int server_sock = -1;
int session_state = STOPPED;
int session_pty = 0;
int session_pid = 0;
int session_cmd_pid = 0;

int off = 0;
int on = 1;

FILE  *console;
FILE  *logger;

int istelnet;
char ruser[32],rhost[32];
char sessionname[64];

/* Uniflex ptty buffers are 224 bytes, reading full 224 causes some kind of blocking */
#define PTYMAX 220
struct buffer {
  unsigned char data[1024];
  unsigned char *start;
  unsigned char *end;
};

/* is this a standard thing? */
#define TERM_VT100 1

typedef struct {
  int type;
  int cols,lines;
  int ttyin, ttyout;
} termparams;

struct termstate {
  int sock;
  int state;
  int code;
  unsigned char optdata[256];
  int optlen;
  termparams term;
  struct buffer bi;
  struct buffer bo;
};

void sendopt(ts, code, option)
struct termstate *ts;
int code;
int option;
{
  unsigned char buf[3];

  buf[0] = IAC;
  buf[1] = (unsigned char) code;
  buf[2] = (unsigned char) option;
  write(ts->sock, buf, 3);
#ifdef LOG  
  fprintf(console, "sendopt: OPTION %d code %d\n", option, code);
#endif
}

void parseopt(ts, code, option)
struct termstate *ts;
int code;
int option;
{

#ifdef LOG  
  fprintf(logger, "parseopt: %d OPTION %d\n", code, option);
#endif
  switch (option) {
    case T_ECHO:
    case T_SGA:
    case TELOPT_NAWS:
      break;

    case TELOPT_LINEMODE:	/* Windows telnet spams this, so dont respond */
	  break;
	  
    case TELOPT_TERMINAL_TYPE:
    case TELOPT_TERMINAL_SPEED:
      sendopt(ts, DO, option);
      break;

    default:
#ifdef LOG
      fprintf(logger, "Unsupported\n");
#endif
      if (code == WILL || code == WONT) {
        sendopt(ts, DONT, option);
      } else {
        sendopt(ts, WONT, option);
      }
  }
}

void parseoptdat(ts, option, data, len)
struct termstate *ts;
int option;
unsigned char *data;
int len;
{
  int cols,lines;

#ifdef LOG  
  fprintf(logger, "parseoptdat: OPTION %d data (%d bytes)\n", option, len);
#endif
  switch (option) {
    case TELOPT_NAWS:
      if (len == 4) {
        cols = ntohs(*(unsigned short *) data);
        lines = ntohs(*(unsigned short *) (data + 2));
        if (cols != 0) ts->term.cols = cols;
        if (lines != 0) ts->term.lines = lines;
#ifdef LOG  
        fprintf(logger, "parseoptdat: term(%d,%d)\n",ts->term.cols,ts->term.lines);
#endif
        /* TODO: send child new window size; we dont have SIGWINCH */

      }
      break;

    case TELOPT_TERMINAL_SPEED:
      break;

    case TELOPT_TERMINAL_TYPE:    
      break;
  }
}

void parse(ts) 
struct termstate *ts;
{
  unsigned char *p = ts->bi.start;
  unsigned char *q = p;
  int c;

  while (p < ts->bi.end) {
    c = *p++;

    switch (ts->state) {
      case STATE_NORMAL:
        if (c == IAC) {
          ts->state = STATE_IAC;
        } else {
          *q++ = c;
        }
        break;

      case STATE_IAC:
        switch (c) {
          case IAC:
            *q++ = c;
            ts->state = STATE_NORMAL;
            break;

          case WILL:
          case WONT:
          case DO:
          case DONT:
            ts->code = c;
            ts->state = STATE_OPT;
            break;

          case SB:
            ts->state = STATE_SB;
            break;

          default:
            ts->state = STATE_NORMAL;
        }
        break;

      case STATE_OPT:
        parseopt(ts, ts->code, c);
        ts->state = STATE_NORMAL;
        break;

      case STATE_SB:
        ts->code = c;
        ts->optlen = 0;
        ts->state = STATE_OPTDAT;
        break;

      case STATE_OPTDAT:
        if (c == IAC) {
          ts->state = STATE_SE;
        } else if (ts->optlen < sizeof(ts->optdata)) {
          ts->optdata[ts->optlen++] = c;
        }
        break;

      case STATE_SE:
        if (c == SE) parseoptdat(ts, ts->code, ts->optdata, ts->optlen);
        ts->state = STATE_NORMAL;
        break;
    } 
  }

  ts->bi.end = q;
}

/************************************************/
char hex[3];
char *int2hex(val)
int val;
{
  hex[0] = hexascii[val >> 4];
  hex[1] = hexascii[val & 15];
  hex[2] = 0;
  return(hex);
}

void
cleanup_child(sig)
int sig;
{
  int n;

    /* /etc/server forks *currently running* telnetd for each new session, meaning each subsequent session has a 
      parent of an earlier session.  A session creates a child to run the shell.
      When the shell dies, a SIGDEAD is sent to its parent to tell it to exit.
      However, because a new session can be a child of an existing session, the SIGDEAD handler can get invoked
      either because the child (shell) has died OR because its other child (another session) has exited..Fun!

      VERY IMPORTANT to establish whether the SIGDEAD is from our child or peer session by checking child
      running status with kill(0).
    */

    /* is our child alive? */
    n = kill(session_cmd_pid, 0);

#ifdef DEBUG
    fprintf(console,"pid(%d): received SIGDEAD\015\012",getpid());
    fprintf(console,"check child with kill(%d,0) => %d)\015\012", session_cmd_pid, n);
#endif

    /* only if our expected child process is dead */
    if (n < 0)
        session_state = STOPPED;
}

void
testsig(sig)
int sig;
{
  int result;
  
  fprintf(console,"signal(%d) for pid(%d)\015\012",sig, getpid());
  fprintf(console,"session_cmd_pid(%d)\015\012", session_cmd_pid);

  session_state = STOPPED;

#if 0
  close(session_pty);
#ifdef DEBUGCONSOLE
  fprintf(console,"session_pty(%d) closed\015\012",session_pty);
#endif
#endif
  
  signal(sig, testsig);
}

int writewithlf(socket, buffer, len)
int socket;
char *buffer;
int len;
{
char *cwp, *nlp;
int rc,n,remain;

buffer[len] = 0;

  /* insert linefeeds */
  remain = len;
  cwp = buffer;
  while(remain > 0)
  {
    nlp = strchr(cwp, '\n');
   if(!nlp)
   {
      break;
   }
   else
   {
      nlp++;
      n = (int)nlp - (int)cwp;
      rc = write(socket, cwp, n);
      if (rc < 0)
          return len - remain;
      rc = write(socket, &linefeed, sizeof(linefeed));
      cwp = nlp;
      remain -= n;
   }
  }

  if (remain > 0)
  {
    rc = write(socket, cwp, remain);
    if (rc < 0)
      return len - remain;
  }

  return len;
}

int telnet_session(din,dout,from)
int din,dout;
char *from;
{
  struct termstate ts;
  int ptfd[2];
  int fdmaster,fdslave;
  int n,rc;
  int last_was_cr;
  int last_read;
  int ptystatus;

  fd_set fd_reads;

  struct sgttyb slave_orig_term_settings; 
  struct sgttyb new_term_settings;
  int i,fd;
  char buffer[64];
  struct timeval timeout;
  char *sessionargv[3];

  /* telnet state */
  memset(&ts, 0, sizeof(struct termstate));
  ts.sock = dout;
  ts.state = STATE_NORMAL;
  ts.term.type = TERM_VT100;
  ts.term.cols = 80;
  ts.term.lines = 30;

  if (istelnet != 0)
  {
    /* Send initial options */
    sendopt(&ts, WILL, T_ECHO);
    sendopt(&ts, WILL, T_SGA);
    sendopt(&ts, WONT, TELOPT_LINEMODE); /* Windows ignores this */
    sendopt(&ts, DO, TELOPT_NAWS);
  }
  
  /* no buffering */
  setbuf(stdin, NULL);
  setbuf(stdout, NULL);

  /* build pty pair */
  rc = create_pty(ptfd);
  if (rc < 0)
  {
    fprintf(console, "create_pty: error: %s\015", strerror(errno));
    exit(1);
  }

  fdslave = ptfd[0];
  fdmaster = ptfd[1];

  session_pty = fdmaster;
#ifdef DEBUG
  fprintf(console, "pid(%d): ppid(%d): connect from %s\015\012", getpid(), getppid(), from);
#endif

  signal(SIGEMT, testsig);
  signal(SIGPIPE, testsig);

  signal(SIGHUP, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  signal(SIGQUIT, SIG_IGN);
  signal(SIGTERM, SIG_IGN);


  signal(SIGDEAD, SIG_IGN);

  system_control(1);

  session_pid = getpid();
  session_cmd_pid = fork();
  if (session_cmd_pid)
  {
#ifdef DEBUG
    fprintf(console, "pid(%d): ptty slave\015\012", session_cmd_pid);
#endif

    /* PARENT */
    n = control_pty(fdmaster, PTY_INQUIRY, 0);
    
    n &= ~(PTY_READ_WAIT);


    n |= (PTY_READ_WAIT);

#if 0
    /* do not process input for Ctrl-C etc */
    n |= (PTY_REMOTE_MODE);
#endif

#ifdef USE_PACKETMODE
    n |= PTY_PACKET_MODE;
#endif
    control_pty(fdmaster, PTY_SET_MODE, n );

    /* needed? */
    control_pty(fdmaster, PTY_START_OUTPUT, 0);

   /* quiet if in r-cmd mode */
   if (istelnet != 0)
      /* motd; Uniflex maps \n to \r so force it in */
      write(dout, copyright, sizeof(copyright));

#ifdef SHOW_MOTD
    fd = open("/etc/log/motd", O_RDONLY);
    if (fd < 0)
    {
      /* a default MOTD */
      write(dout, welcomemotd, sizeof(welcomemotd));
    }
    else
    {
      while((i = (int)read(fd, buffer, sizeof(buffer)-1)) > 0)
      {
        buffer[i] = '\0';
        write(dout, buffer, i);
      }
      close(fd);
    }
#endif
    
    /* Close the slave side of the PTY */
    close(fdslave);

    /* see handler comment for /etc/server fork quirk */
    signal(SIGDEAD, cleanup_child);
    
    last_was_cr = 0;
    /* we want to immediately check if there is any initial output */
    last_read = 1;
    while(session_state != STOPPED)
    {
        /* Uniflex select appears to only expect actual socket fds (not ptty, not stdin) */
        /* having stdin in the FD_SET wreaks havoc */
        FD_ZERO(&fd_reads);
        n = 0;
        
        FD_SET(din, &fd_reads);
        if (din > n)
          n = din;

        /* Uniflex select() returns immediately when adding fdmaster to the FDSET..*always* saying its ready to read..buts its not 
            fdmaster is a ptty not a socket..
        */

        timeout.tv_sec = 1;
        timeout.tv_usec = 0;
        if (last_read > 0)
        {
            /* if there is slave output, for a few loops use a short timeout */
            timeout.tv_sec = 0;
            timeout.tv_usec = 50000;
            last_read--;
        }

#ifdef TEK4404
        /* Uniflex select(), for reasons unknown (but appears to be related to when lots of writes to ptty) 
        sometimes does not timeout(!) so requires keyboard input to progress..
        */
#else
        FD_SET(fdmaster, &fd_reads);
        if (fdmaster > n)
          n = fdmaster;
#endif
        errno = 0;
        /* fprintf(console, "pid(%d): select n(%d)\015\012", getpid(), n + 1);*/
        rc = select(n + 1, &fd_reads, NULL, NULL, &timeout);
        /* fprintf(console, "pid(%d): ** select n(%d) timeout(%d) => %d 0x%4.4x\015\012", getpid(), n + 1, timeout.tv_sec * 1000000 + timeout.tv_usec, rc, ptystatus); */

        if (rc < 0)
        {
#ifdef DEBUG
            fprintf(console, "pid(%d): select(): error: %s\015\012", getpid(), strerror(errno)); 
#endif
        	if (errno != EINTR)
        	{
              fprintf(console,"break on %d\015\012",errno);
              break;
            }

#ifdef DEBUG
            fprintf(console,"continuing on %d with state = %d\015\012",errno, session_state);
#endif
            errno = 0;
            continue;
        }
        else

        if (rc == 0)
        {
          /* fprintf(console, "select(): nothing from %d\015", din); */
        }
        else

        /* read any socket input (din) and send to slave input */
        if (FD_ISSET(din, &fd_reads))
        {
          /* we have no input data still pending to be written, read some more */
          if (ts.bi.start == ts.bi.end)
          {
#ifdef DEBUGCONSOLE_
fprintf(console, "**Read din\015\012");
#endif
              n = (int)read(din, ts.bi.data, sizeof(ts.bi.data));

              if (n < 0)
              {
                fprintf(console, "din read() error: %s\015\012", strerror(errno));
                if (errno != EINTR && errno != EWOULDBLOCK)
                {
                  break;
                }

                continue;
              }

#if 0
              /* Convert cr nul to cr lf. */
              for (i = 0; i < n; ++i) {
                unsigned char ch = ts.bi.data[i];
                if (ch == 0 && last_was_cr) ts.bi.data[i] = '\n';
                last_was_cr = (ch == '\r');
              }
#endif

              ts.bi.start = ts.bi.data;
              ts.bi.end = ts.bi.data + n;
          }

#if 1
          /* Parse user input for telnet options */
          if (istelnet != 0)
             parse(&ts);
#endif

          /* send any socket input to slave (fdmaster) */
          if (ts.bi.start != ts.bi.end)
          {
            /* Uniflex pty does not handle Ctrl-D! */
            if (ts.bi.start[0] == CTRL('D'))
            {
                /* should skip iff RAW mode.. */

                /* we would like to kill any buffered output */
                control_pty(fdmaster, PTY_FLUSH_WRITE, 0);
                write(dout, "SIGHUP\015", 8);
#ifdef DEBUG
                fprintf(console, "sent SIGHUP to pid(%d)\015\012", session_cmd_pid);
#endif
                kill(session_cmd_pid, SIGHUP);
                break;
            }
            else
            if (ts.bi.start[0] == CTRL('S'))
            {
                /* should skip iff RAW mode.. */

                /* we would like to kill any buffered output */
                control_pty(fdmaster, PTY_STOP_OUTPUT, 0);
            }
            else
            if (ts.bi.start[0] == CTRL('Q'))
            {
                /* should skip iff RAW mode.. */

                /* we would like to kill any buffered output */
                control_pty(fdmaster, PTY_START_OUTPUT, 0);
            }
            

            {
#ifdef DEBUGCONSOLE_
                fprintf(console, "**Write master %d bytes\015\012", ts.bi.end - ts.bi.start);
#endif
                n = (int)write(fdmaster, ts.bi.start, ts.bi.end - ts.bi.start);
                if (n < 0)
                {
                    fprintf(console, "fdmaster write() error: %s\015\012", strerror(errno));
                    if (errno != EINTR && errno != EWOULDBLOCK)
                    {
                        break;
                    }
                    continue;
                }

                ts.bi.start += n;
            }
          }
        }

        /* read any slave output (fdmaster) and send to socket */
        /* select says bytes to read but read busy waits forever.. */
        /* select just doesn't work with pty descriptors */
        
#ifdef TEK4404
        ptystatus = control_pty(fdmaster, PTY_INQUIRY, 0);
        while (ptystatus & PTY_OUTPUT_QUEUED)
#else
        if (FD_ISSET(fdmaster, &fd_reads))
#endif
        {
          /* Data available from application */

          /* we have no ouput data still pending to be written, read some more */
          if (ts.bo.start == ts.bo.end)
          {
#ifdef DEBUGCONSOLE
            fprintf(console, "** TRY Read fdmaster %d bytes\015\012", sizeof(ts.bo.data));
#endif
              /* Q: is there a bug in uniflex ptty buffering?  when reading max amount (224) a few times, select() then does not timeout..  */
            n = (int)read(fdmaster, ts.bo.data, PTYMAX);
#ifdef DEBUG
            fprintf(console, "**Read fdmaster %d bytes\015\012", n);
#endif
            if (n < 0)
            {
              fprintf(console, "fdmaster read() error: %s\015\012", strerror(errno));
              if (errno != EINTR && errno != EWOULDBLOCK)
              {
              	session_state = STOPPED;
                break;
              }

              continue;
            }

            if (n == 0)
            {
            	if (errno && errno != EINTR && errno != EWOULDBLOCK)
                  fprintf(console,"broken connection: error: %s\015\012",strerror(errno));
                break;
            }
            else
            if (n == sizeof(ts.bo.data))
            {
              fprintf(console,"read filled whole buffer\015\012");
            }

#ifdef USE_PACKETMODE
            /* is there data available? */
            if (ts.bo.data[0] == 0 && ts.bo.data[1] == 0)
            {
                ts.bo.start = ts.bo.data + 2;
                ts.bo.end = ts.bo.start + n - 2;

                last_read = 5;
            }
            else
            {
                ptystatus = (ts.bo.data[0]);
                fprintf(console, "packetmode: %4.4x\n", ptystatus);
            }
#else
            ts.bo.start = ts.bo.data;
            ts.bo.end = ts.bo.start + n;
            last_read = 5;
#endif
          }
          else
          {
              fprintf(console, "still pending output %d bytes\015\012", ts.bo.end - ts.bo.start);
          }
        
          /* send all pending output */
          while (ts.bo.start != ts.bo.end)
          {
#ifdef DEBUG
              fprintf(console, "** TRY write dout %d bytes \015\012", ts.bo.end - ts.bo.start);
#endif
            n = (int)write(dout, ts.bo.start, ts.bo.end - ts.bo.start);
            if (n > 0 && n < ts.bo.end - ts.bo.start)
            {
              fprintf(console, "output choked\015\012");
            }
#ifdef DEBUGCONSOLE
            fprintf(console, "**Wrote dout %d bytes \015\012", n);
#endif

            if (n < 0)
            {
              fprintf(console, "dout write() error: %s\015\012", strerror(errno));

              if (errno && errno != EINTR && errno != EWOULDBLOCK)
              {
              	session_state = STOPPED;
                break;
              }

              /* keep trying to output */
              continue;
            }
            else
            if (n == 0)
            {
#ifdef DEBUG
                fprintf(console, "dout write() ZERO error: %s\015\012", strerror(errno));
#endif
                break;
            }

            ts.bo.start += n;
          }
#ifdef TEK4404
          ptystatus = control_pty(fdmaster, PTY_INQUIRY, 0);
#ifdef DEBUG
          if (ptystatus & PTY_OUTPUT_QUEUED)
              fprintf(console, "pid(%d): STILL PTY_OUTPUT_QUEUED\015\012", session_cmd_pid);
#endif
#endif
        }

#ifdef TEK4404
        /* check EOF */
        if (ptystatus & PTY_EOF)
        {
#ifdef DEBUG
            fprintf(console, "pid(%d): PTY_EOF\015\012", session_cmd_pid);
#endif
            break;
        }
#endif
      }

      /* ensure its dead */
      kill(session_cmd_pid, SIGQUIT); 

      /* reap child process OR another session process! (see SIGDEAD handler) */
      n = wait(&rc);
#ifdef DEBUG
      fprintf(console, "Collect ptty slave pid(%d) => %d\015\012", n, rc);
#endif

#if 0
      /* is it our child? */
      if (n != session_cmd_pid)
      {
        /* ok, so now try reap our child! */
        n = wait(&rc);
#ifdef DEBUG
        fprintf(console, "Collect ptty slave pid(%d) => %d\015\012", n, rc);
#endif
      }
#endif

  }
  else
  {
    /* CHILD */
    signal(SIGALRM, SIG_DFL);

    signal(SIGQUIT, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);

    /* Close the master side of the PTY */
    close(fdmaster);

#if 1
    rc = gtty(fdslave, &slave_orig_term_settings);
    new_term_settings = slave_orig_term_settings;
    new_term_settings.sg_flag |= CBREAK;
    new_term_settings.sg_prot |= ESC;
    new_term_settings.sg_prot |= OXON;
    new_term_settings.sg_prot |= TRANS;
    new_term_settings.sg_prot |= ANY;
    stty(fdslave, &new_term_settings);
#endif

    /* make a friendly name */
    if (istelnet)
    {
      strcpy(sessionname, "telnet_client");
    }
    else
    {
      strcpy(sessionname, "rlogin_");
      strcat(sessionname, ruser);
    }

    sessionargv[0] = sessionname;
    sessionargv[1] = from;
    sessionargv[2] = NULL;
      
#ifdef TEK4404
    /* calls pty_make_controlling_terminal */
    system_control(2, fdslave);
#endif

    dup2(fdslave, 0); /* PTY becomes standard input (0) */
    dup2(fdslave, 1); /* PTY becomes standard output (1) */
    dup2(fdslave, 2);  /* PTY becomes standard error (2) */

    /* As the child is a session leader, set the controlling terminal to be the slave side of the PTY */
    /* (Mandatory for programs like the shell to make them manage correctly their outputs) */
    
    /* ioctl(0, TIOCSCTTY, 1); */

    /* Now the original file descriptor is useless */
    close(fdslave);

    /* Execution of the program */
    {
      /* launch cmd */
      /* /etc/login checks argv[0] to decide functionality, so we cannot 
         use our sessionargv friendly naming
      */
      rc = execve(istelnet ? telnetprocess[0] : shellprocess[0], 
                  istelnet ? telnetprocess : sessionargv,
                  envp);
      if (rc < 0)
      {
        fprintf(console, "exec failed: error:\n", strerror(errno));
      }
    }

    /* error */
    return errno;
  }

#ifdef DEBUG
  fprintf(console, "EXIT telnet_session\015\012");
#endif
  return errno;
}

void
cleanup_and_exit(sig)
int sig;
{
#ifdef DEBUG
  fprintf(console,"cleanup telnetd on %d\015",sig);
#endif
  close(server_sock);
  session_state = STOPPED;
}
void
cleanup_session(sig)
int sig;
{
  int rc,pid;
  
  pid = wait(&rc);
#ifdef DEBUG
  fprintf(console,"cleanup session: telnet proc(%d)\015\012",pid);
#endif

  signal(SIGDEAD, cleanup_session);
}

void logtime(f)
FILE* f;
{
  time_t timestamp;
  struct tm *ts;

    timestamp = time(NULL);
    ts = localtime(&timestamp);
    fprintf(f, "%2.2d-%2.2d-%4.4d %2.2d:%2.2d",
        ts->tm_mday, ts->tm_mon+1, ts->tm_year+1900,
        ts->tm_hour, ts->tm_min);
}

int
main(argc,argv)
int argc;
char **argv;
{
  int newsock;
  int rc;
  int pair[2];
  struct in_sockaddr serv_addr;
  struct in_sockaddr cli_addr;
  socklen_t cli_addr_len;
#ifdef TEK4404
  socketopt opt;
#endif
  int reuse = 1;
  int reusesize = sizeof(reuse);
  char buffer[64];
  char *rparams;
    
  logger = fopen(nget_str("console"), "a");
  console = fopen("/dev/console", "a");

  /* used this to break into select because timeout sometimes fails to work */
  signal(SIGALRM, SIG_IGN);

  session_state = RUNNING;

   /* listen for connections too? */
  if (argc > 1 && !strcmp(argv[1],"-s"))
  {
    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock < 0) {
      fprintf(console, "socket: %s\n",strerror(errno));
      return 1;
    }

#ifdef TEK4404
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, (char *)&reuse, &reusesize);
#else
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, (char *)&reuse, sizeof(reusesize));
#endif

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = INADDR_ANY;
    serv_addr.sin_port = htons(IPO_TELNET);
    rc = bind(server_sock, (struct sockaddr *) & serv_addr, sizeof serv_addr);
    if (rc < 0) {
      fprintf(console, "bind: %s\n",strerror(errno));
      close(server_sock);
      return errno;
    }

     signal(SIGINT, SIG_IGN);
     signal(SIGQUIT, SIG_IGN);
     
     signal(SIGTERM, cleanup_and_exit);
     signal(SIGDEAD, cleanup_session);

    rc = listen(server_sock, 5);
    if (rc < 0) {
      fprintf(console, "listen: %s\n",strerror(errno));
      close(server_sock);
      return errno;
    }

    fprintf(console, "telnetd started\n");
    while (session_state == RUNNING)
    {
      newsock = 0;
      while (session_state == RUNNING && newsock <= 0)
      {
        newsock = accept(server_sock, (struct sockaddr *) & cli_addr, &cli_addr_len);
        if (newsock < 0){
          if (errno == EINTR) continue;
          if (errno == ETIMEDOUT) continue;
          if (errno == ENETUNREACH) continue;
          if (errno == EHOSTUNREACH) continue;
          if (errno == ECONNRESET) continue;
          if (errno == ENETDOWN) continue;
          if (errno == ENOPROTOOPT) continue;

          fprintf(console, "accept: error %d (%s)\n", errno, strerror(errno));
          close(server_sock);
          return errno;
        }
      }
      
      if (session_state == STOPPED) break;

#ifdef TEK4404
      setsockopt(newsock, SOL_SOCKET, SO_DONTLINGER, (char *)&reuse, &reusesize);
      /* is turning off Nagle supported? */
#else
      //setsockopt(newsock, SOL_SOCKET, SO_DONTLINGER, (char *)&reuse, sizeof(reusesize));
      setsockopt(newsock, IPPROTO_TCP, TCP_NODELAY, &off, sizeof(off));
#endif

      /* Uniflex accept() doesn't fill this in.. */
      cli_addr_len = sizeof(cli_addr);
      rc = getpeername(newsock, (struct sockaddr *) &cli_addr, &cli_addr_len);

      if (fork())
      {
        logtime(logger);
        fprintf(logger, ": connect from %s\015\012", inet_ntoa(cli_addr.sin_addr.s_addr));
      
        /* rate limiting */
        sleep(2);
        close(newsock);
      }
      else
      {
        close(server_sock);
        
        argv[0] = "client";

        rc = telnet_session(newsock, newsock, inet_ntoa(cli_addr.sin_addr.s_addr));
      
        logtime(logger);
        fprintf(logger, ": disconnect from %s\015\012",  inet_ntoa(cli_addr.sin_addr.s_addr));

        break;
      }

    }
    
    close(server_sock);
  }
#ifdef TEK4404
  else
  {
    struct stat s;
    
    /* Uniflex accept() doesn't fill this in.. */
    cli_addr_len = sizeof(cli_addr);
    rc = getpeername(fileno(stdin), (struct sockaddr *) &cli_addr, &cli_addr_len);

    fstat(0, &s);
    if (s.st_mode & S_IFPIPE)
    {
      /* is it a Berkeley r-command */
      nonblocking(fileno(stdin));
      rc = read(fileno(stdin), buffer, sizeof(buffer));
      blocking(fileno(stdin));

      logtime(logger);
      if (rc > 0 && buffer[0] == 0)
      {
      	rparams = buffer + 1;
     	strcpy(ruser, rparams);
        fprintf(logger, ": rlogin user: %s", ruser);
        rparams += strlen(ruser) + 1;
     	rc -= strlen(ruser) + 1;
     	if (rc > 0)
     	{
          strcpy(rhost, rparams);
          fprintf(logger, " host: %s", rhost);
          rparams += strlen(rhost) + 1;
          rc -= strlen(rhost) + 1;
        }

        if (rc > 0)
        {
          fprintf(logger, " term: %s", rparams);
        }
             
        /* r-cmd handshake */
        write(1,"",1);

        istelnet = 0;
        
        /* rlogin_session(0,1,"local"); */
     }
     else
     {
        fprintf(logger, ": telnet login");
        istelnet = 1;
     }

     fprintf(logger, "\n");
     fflush(logger);

      /* use socketpair */
      rc = telnet_session(fileno(stdin), fileno(stdout), inet_ntoa(cli_addr.sin_addr.s_addr));
    }
    else
    {
      fprintf(console, "stdin is not a pipe.\n");	
    }
  }
#endif

  fclose(console);
  return 0;
}

