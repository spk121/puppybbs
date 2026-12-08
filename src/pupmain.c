#define _DEFAULT_SOURCE 1
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>
#ifdef PUP_NET
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif
#include "ascii.h"
#include "compat.h"
#include "driver.h"		/* MSDOS */
#include "mdmfunc.h"
#include "modemio.h"
#include "ms-c.h"
#include "pup.h"
#include "puppy.h"
#include "sched.h"

struct _pup pup;		/* main system file */
struct _clr caller;		/* current caller logged in */

struct _msg *msg;	/* msg base index */

FLAG test;		/* 1 == test mode, (no modem) */
FLAG localin;		/* 1 == simultaneous keyboards */
BYTE lmtstate;		/* 0 - 2, caller time limit warning state */
int limit;		/* time limit in force, or 0 for no limit */
int klimit;		/* download limit in force */

/* Local system shit */

FLAG _abort;		/* True if ^C typed. */
FLAG doscode;		/* DOS error code */
char column;		/* column number, */
char line;
char months[13][4] = {	/* table of month names */
	"Eh?","Jan","Feb","Mar","Apr","May","Jun","Jul",
	"Aug","Sep","Oct","Nov","Dec"
};

/* XMODEM protocol module */

int totl_files;		/* how many failed, */
int totl_errors;	/* error count, soft errors incl */
int totl_blocks;	/* number blocks sent, */
char crcmode;		/* 1 if CRC mode, */
char filemode;		/* transfer type; XMODEM, MODEM7, TELINK */

/* Modem variables */

WORD linkrate;		/* baud rate to/from modem */
WORD datarate;		/* baud rate to/from caller */
FLAG cd_flag;		/* true == ignore CD line */

/* Local text buffer */

char *text;		/* work buffer */
int textsize;		/* and its size */

/* ------------------------------------------------------------------ */

static void banner(void)
{
	lprintf("Pup bulletin board, version 2a, 23 Dec 87\r\n");
	lprintf("Tom Jennings, 164 Shipley\r\n");
	lprintf("San Francisco CA 94107 USA\r\n");
	lprintf("(k) all rights reversed\r\n");
#ifdef PUP_SERIAL
	lprintf("Linux serial/modem version\r\n");
#else
	lprintf("Linux network (ssh/telnet) version\r\n");
#endif
}

/* A message the person running the program must see, even if the
network version has no log. */

static void fatal(const char *s)
{
	lputs(s);
	fputs(s, stderr);
	exit(1);
}

/* Load the system file. */

static void load_sys(void)
{
	int i;

	i= xopen2("PUPPY.SYS",0);			/* load the system file */
	if (i == -1) fatal("Can't find PUPPY.SYS (run set-pup first)\r\n");
	memset(&pup, 0, sizeof(pup));
	xread(i,&pup,sizeof(struct _pup));	/* read it in, */
	xclose(i);

	iodev= pup.iodev;			/* MSDOS stuff the drivers */
	cd_bit= pup.cd_bit;			/* MSDOS with setup info */
}

/* Re-read the parts of the system file that change as callers use the
system, in case some other copy of Pup (the other version, or another
network connection) has been running since we started. */

static void refresh_sys(void)
{
	struct _pup p;
	int i;

	i= xopen2("PUPPY.SYS",0);
	if (i == -1) return;
	if (xread(i,&p,sizeof(struct _pup)) > 0) {
		pup.callers= p.callers;
		pup.quote_pos= p.quote_pos;
		pup.top= p.top;
		pup.msgnbr= p.msgnbr;
	}
	xclose(i);
}

/* Allocate the message index and text buffer. */

static void setup_memory(void)
{
	int i;

	allmem();				/* MSDOS get all available memory */
	textsize= sizmem();			/* MSDOS how much mem we have */
	text= getmem(textsize);			/* MSDOS get it all, */
	if (text == NULL) fatal("Out of memory!\r\n");

	if ((pup.messages <= 0) || (pup.msgsize <= 0) || (pup.callsize == 0))
		fatal("PUPPY.SYS is bad (run set-pup again)\r\n");
	i= pup.messages * sizeof(struct _msg);
	if (i > textsize) {			/* allocate room for msg index */
		fatal("You have too many messages!\r\n");
	}
	msg= (struct _msg *) text;		/* ptr to message file index */
	textsize -= i;				/* account for it, */
	text += i;				/* advance the pointer */

	if (pup.msgsize + 256 > textsize) {	/* room for message entry */
		fatal("Message-size is too big!\r\n");
	}
}

/* Pup is a one line BBS; only one caller at a time can use the data
files. Both versions lock PUPPY.SYS while a caller is on. */

static int lock_fd = -1;

static int session_lock(void)
{
	lock_fd= open("PUPPY.SYS", O_RDONLY);
	if (lock_fd == -1) return(1);		/* oh well */
	if (flock(lock_fd, LOCK_EX | LOCK_NB) == -1) {
		close(lock_fd);
		lock_fd= -1;
		return(0);
	}
	return(1);
}

static void session_unlock(void)
{
	if (lock_fd != -1) {
		flock(lock_fd, LOCK_UN);
		close(lock_fd);
		lock_fd= -1;
	}
}

/* Raw string to the caller, for before anyone logged in. */

static void line_puts(const char *s)
{
	while (*s) _mconout(*s++);
}

#ifdef PUP_SERIAL
/* ================================================================== */
/*  The dial-up BBS                                                   */
/* ================================================================== */

/* Handle one caller: remote (modem) or local (sysop at the keyboard). */

static void caller_session(int local)
{
	if (! session_lock()) {
		lprintf("Pup says: \"Somebody else is using the BBS files!\"\r\n");
		if (! local) {
			line_puts("\r\nPup says: \"I'm busy, call back later!\"\r\n");
			delay(100);
			discon();
		}
		return;
	}
	refresh_sys();
	test= local;			/* do test mode */
	puppy();			/* take the pup for a WOC */
	test= 0;
	session_unlock();
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"usage: %s [-d device] [-f]\n"
		"  -d device  serial port the modem is on (default: PUP.SET\n"
		"             serial-device, else /dev/ttyS<io-port>)\n"
		"  -f         use RTS/CTS hardware flow control\n"
		"Run it in the directory with PUPPY.SYS (see set-pup).\n", prog);
	exit(1);
}

int main(int argc, char **argv)
{
	int i;
	FLAG evtmsg;		/* 1 == we announced upcoming event */
	FLAG rdymsg;		/* 1 == we announced "waiting ... " */
	FLAG mdmmsg;		/* 1 == we initialized the modem */

	while ((i= getopt(argc, argv, "d:fh")) != -1) {
		switch (i) {
			case 'd':
				strncpy(serial_device, optarg, SS - 1);
				break;
			case 'f': serial_rtscts= 1; break;
			default: usage(argv[0]);
		}
	}

	lcon_init(NULL);
	banner();
	test= 0;				/* not test mode */
	load_sys();
	setup_memory();

/*
	*************** The Big Loop. **************
*/
	set_clk();				/* install clock */
	init();					/* start up hardware, */

	evtmsg= 0;				/* no event warning yet */
	rdymsg= 0;				/* no ready message yet */
	mdmmsg= 0;				/* no modem init */

	while (doscode == 0) {			/* exit-to-DOS code */

		switch (keyhit()) {		/* poll the keyboard */
			case '?':
				lprintf("\"L\"    Login to Pup\r\n");
				lprintf("\"I\"    Init the modem\r\n");
				lprintf("^C     Return to DOS\r\n");
				rdymsg= 0;
				break;

			case ETX: case 'q': case 'Q': doscode= 1; break;
			case 'i': case 'I': 	/* Init modem */
				if (! _mopen()) init();	/* try the port again */
				mdmmsg= 0;
				rdymsg= 0;
				break;

			case 'l': case 'L':	/* Local Login */
				caller_session(1);
				rdymsg= 0;
				break;
		}
		if (doscode) break;

		i= til_sched('?',0 /*,0 */);		/* ask the scheduler whats up */
		if (i != -1) {			/* if an event NOW */
			if (pup.sched[i].tag == 'X') {
				doscode= pup.sched[i].len;
				markevt(i);	/* flag it as run */
				lprintf("Pup says: \"Event #%d X ERRORLEVEL %d\"\r\n",i,doscode);
				break;		/* terminate Big Loop */
			}
			lprintf("Pup says: \"FidoNet %c\"\r\n",pup.sched[i].tag);
			markevt(i);		/* (no FidoNet yet) */
			evtmsg= 0;		/* need messages */
			rdymsg= 0;
			mdmmsg= 0;
			continue;		/* check for more events, etc */
		}
		i= til_sched('?',10 /*,0 */);		/* ask the scheduler whats up */
		if (i != -1) {			/* if an event within 10 minutes */
			if (! evtmsg) lprintf("Pup says: \"Event within 10 minutes\"\r\n");
			evtmsg= 1;
			idle_wait(1000);
			continue;		/* no modem/caller stuff */
		}
		if (! mdmmsg) {
			mdmmsg= 1;
			rdymsg= 0;
			if (_mopen()) init_modem(pup.mdmstr);	/* wake up the modem */
			else lprintf("Pup says: \"No modem! Local logins only\"\r\n");
		}
		if (! rdymsg) lprintf("Pup says: \"Waiting for something to do (?=help)\"\r\n");
		rdymsg= 1;

/* OK, no events etc. If the phone rings, answer it. If TSYNC is received
during the signon process, it drops into Incoming Mail. */
		if (answer() > 0) {		/* if an incoming call, */
			caller_session(0);
			rdymsg= 0;
		}
		idle_wait(100);			/* don't hog the CPU */
	}

	reset_clk();				/* turn off clock, */
	uninit();				/* always ints off, etc */
	lcon_restore();
	exit(doscode);				/* back to DOS */
}

#endif /* PUP_SERIAL */

#ifdef PUP_NET
/* ================================================================== */
/*  The ssh / telnet BBS                                              */
/* ================================================================== */

/* Handle one caller on the given file descriptors. */

static int net_caller(int infd, int outfd, int telnet)
{
	net_session(infd, outfd, telnet);
	if (! session_lock()) {
		lprintf("Pup says: \"Busy, turned a caller away\"\r\n");
		line_puts("\r\nPup says: \"Somebody else is on right now. Try again later!\"\r\n");
		discon();
		return(1);
	}
	refresh_sys();
	test= 0;
	cd_flag= 0;
	puppy();
	discon();
	session_unlock();
	return(doscode);
}

/* Make a listening socket from the first address of the given family
(0 == any) that works. */

static int try_listen(struct addrinfo *res, int family, int dual)
{
	struct addrinfo *ai;
	int s, on = 1, off = 0;

	for (ai= res; ai; ai= ai->ai_next) {
		if (family && (ai->ai_family != family)) continue;
		s= socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (s == -1) continue;
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
		if (dual && (ai->ai_family == AF_INET6))	/* IPv4 too */
			setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
		if ((bind(s, ai->ai_addr, ai->ai_addrlen) == 0) && (listen(s, 8) == 0))
			return(s);
		close(s);
	}
	return(-1);
}

/* Built-in telnet server: one process per connection. */

static int net_listen(char *spec, int telnet)
{
	struct addrinfo hints, *res;
	char *host, *port;
	int s = -1, err;

	port= strrchr(spec, ':');
	if (port) {
		*port++= '\0';
		host= spec;
		if (*host == '[') {		/* [ipv6]:port */
			host++;
			if (*host && (host[strlen(host) - 1] == ']'))
				host[strlen(host) - 1]= '\0';
		}
		if (*host == '\0') host= NULL;
	} else {
		port= spec;
		host= NULL;
	}

	memset(&hints, 0, sizeof(hints));
	hints.ai_family= AF_UNSPEC;
	hints.ai_socktype= SOCK_STREAM;
	hints.ai_flags= AI_PASSIVE;
	err= getaddrinfo(host, port, &hints, &res);
	if (err) {
		fprintf(stderr, "Can't listen on %s: %s\n", port, gai_strerror(err));
		return(1);
	}
	if (host == NULL) s= try_listen(res, AF_INET6, 1);	/* v4 and v6 */
	if (s == -1) s= try_listen(res, 0, 0);
	freeaddrinfo(res);
	if (s == -1) {
		fprintf(stderr, "Can't listen on port %s: %s\n", port, strerror(errno));
		return(1);
	}

	signal(SIGCHLD, SIG_IGN);		/* no zombies */
	signal(SIGPIPE, SIG_IGN);
	lprintf("Pup says: \"Waiting for callers on port %s\"\r\n", port);

	while (1) {
		struct sockaddr_storage sa;
		socklen_t salen = sizeof(sa);
		char who[NI_MAXHOST];
		pid_t pid;
		int c;

		c= accept(s, (struct sockaddr *) &sa, &salen);
		if (c == -1) {
			if (errno == EINTR) continue;
			lprintf("accept: %s\r\n", strerror(errno));
			sleep(1);
			continue;
		}
		if (getnameinfo((struct sockaddr *) &sa, salen, who, sizeof(who),
		    NULL, 0, NI_NUMERICHOST) != 0) strcpy(who, "?");
		lprintf("Pup says: \"Call from %s\"\r\n", who);

		pid= fork();
		if (pid == 0) {			/* the child: the caller */
			close(s);
			signal(SIGCHLD, SIG_DFL);
			exit(net_caller(c, c, telnet));
		}
		if (pid == -1) lprintf("fork: %s\r\n", strerror(errno));
		close(c);
	}
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"usage: %s [-C dir] [-L logfile] [-T|-R] [-l [host:]port]\n"
		"  Without -l, the caller is on stdin/stdout: use it as an ssh\n"
		"  ForceCommand or login shell, or from inetd/xinetd/systemd.\n"
		"  -l port    run a telnet server on this port\n"
		"  -C dir     the BBS directory (where PUPPY.SYS is)\n"
		"  -L file    sysop log file (\"-\" is stdout; default with -l)\n"
		"  -T         do telnet protocol (default for sockets)\n"
		"  -R         raw, no telnet protocol (default for ttys, pipes)\n",
		prog);
	exit(1);
}

int main(int argc, char **argv)
{
	char *listen_on = NULL;
	char *logfile = NULL;
	char *dir = NULL;
	int telnet = -1;		/* -1 == guess */
	struct stat st;
	int i;

	while ((i= getopt(argc, argv, "C:L:TRl:h")) != -1) {
		switch (i) {
			case 'C': dir= optarg; break;
			case 'L': logfile= optarg; break;
			case 'T': telnet= 1; break;
			case 'R': telnet= 0; break;
			case 'l': listen_on= optarg; break;
			default: usage(argv[0]);
		}
	}
	if (dir && (chdir(dir) == -1)) {
		fprintf(stderr, "Can't change to %s: %s\n", dir, strerror(errno));
		exit(1);
	}
	if (listen_on && (logfile == NULL)) logfile= "-";
	lcon_init(logfile);
	banner();
	load_sys();
	setup_memory();
	set_clk();
	init();

	if (listen_on) {
		if (telnet == -1) telnet= 1;
		exit(net_listen(listen_on, telnet));
	}

	/* The caller is on stdin/stdout. If it's a socket (inetd etc)
	assume telnet; if it's a terminal (ssh) or pipe, don't. */
	if (telnet == -1)
		telnet= (fstat(STDIN_FILENO, &st) == 0) && S_ISSOCK(st.st_mode);
	exit(net_caller(STDIN_FILENO, STDOUT_FILENO, telnet));
}

#endif /* PUP_NET */
