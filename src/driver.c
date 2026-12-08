/*
	Puppy hardware driver for Linux (POSIX).

	Built with -DPUP_SERIAL this drives a modem on a serial port.
	Built with -DPUP_NET it talks to a caller on a file descriptor
	(stdin/stdout from sshd/inetd, or a socket from the telnet listener).

	See driver.h for the interface.
*/
#ifdef _WIN32
#error "This driver is for Linux/POSIX systems."
#endif

#define _DEFAULT_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include "ascii.h"
#include "compat.h"
#include "driver.h"
#include "ms-c.h"
#include "puppy.h"
#include "pupmem.h"

/* Standard Fido driver parameters. These must be static variables. These
are assumed to be set properly by init() in the hardware specific driver. */

/* CRT variables */
unsigned cols = 80;		/* number of CRT columns */
unsigned lines = 24;		/* number of CRT lines, total */
unsigned top = 0;		/* first line NUMBER */
unsigned bottom = 23;		/* bottom line NUMBER */

char ulcorner = '+';		/* graphic characters for boxes */
char urcorner = '+';
char llcorner = '+';
char lrcorner = '+';
char vertbar = '|';
char horizbar = '-';

char graph_on[80] = "";		/* enable graphics */
char graph_off[80] = "";	/* disable graphics */

/* Modem variables */

uint16_t cd_bit = 0x80;		/* bit to test for Carrier Detect, */
uint16_t iodev = 0;		/* serial channel number */

/* Sets the screen variables. */
void scrinit(void)
{
	cols = 80;		/* number of CRT columns */
	lines = 24;		/* number of CRT lines, total */
	top = 0;		/* first line NUMBER */
	bottom = 23;		/* bottom line NUMBER */

	ulcorner = '+';		/* graphic characters for boxes */
	urcorner = '+';
	llcorner = '+';
	lrcorner = '+';
	vertbar = '|';
	horizbar = '-';
}

/* ------------------------------------------------------------------ */
/* Clock                                                               */
/* ------------------------------------------------------------------ */

static long session_start;	/* clk_ms() at clr_clk() */

long clk_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long) ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

int clk_minutes(void)
{
	return (int) ((clk_ms() - session_start) / 60000L);
}

void clr_clk(void)
{
	session_start = clk_ms();
}

void set_clk(void)
{
	clr_clk();
}

void reset_clk(void)
{
}

/* Wait for any of the file descriptors to become readable, or timeout. */

static int wait_fds(int fd1, int fd2, long ms)
{
	struct pollfd p[2];
	int n = 0;

	if (fd1 >= 0) { p[n].fd = fd1; p[n].events = POLLIN; p[n].revents = 0; n++; }
	if (fd2 >= 0) { p[n].fd = fd2; p[n].events = POLLIN; p[n].revents = 0; n++; }
	if (ms < 0) ms = 0;
	if (n == 0) {
		struct timespec ts;
		ts.tv_sec = ms / 1000;
		ts.tv_nsec = (ms % 1000) * 1000000L;
		nanosleep(&ts, NULL);
		return 0;
	}
	return poll(p, n, (int) ms) > 0;
}

/* Write a buffer, waiting if the descriptor is non-blocking and full.
Returns -1 on a real error. */

static int write_all(int fd, const unsigned char *buf, size_t n)
{
	while (n > 0) {
		ssize_t w = write(fd, buf, n);
		if (w > 0) {
			buf += w;
			n -= (size_t) w;
		} else if ((w == -1) && (errno == EINTR)) {
			continue;
		} else if ((w == -1) && ((errno == EAGAIN) || (errno == EWOULDBLOCK))) {
			struct pollfd p;
			p.fd = fd; p.events = POLLOUT; p.revents = 0;
			if (poll(&p, 1, 30000) <= 0) return -1;	/* stuck */
		} else {
			return -1;
		}
	}
	return 0;
}

#ifdef PUP_SERIAL
/* ================================================================== */
/*                                                                    */
/*  SERIAL PORT / MODEM DRIVER                                        */
/*                                                                    */
/* ================================================================== */

char serial_device[SS] = "";	/* from the command line, if any */
int serial_rtscts = 0;		/* 1 == hardware flow control */

static int port_fd = -1;	/* the open serial port */
static int next_char = -1;	/* one character lookahead */

/* Full hardware initialization. Opens the serial port, sets it to
raw 8N1 at the max. baud rate, raises DTR. */

void init(void)
{
	char dev[SS + 16];
	struct termios tios;

	scrinit();

	if (*serial_device) strcpy(dev, serial_device);
	else if (*pup.device) strcpy(dev, pup.device);
	else sprintf(dev, "/dev/ttyS%u", (unsigned) iodev);

	/* O_NONBLOCK so that open() doesn't wait for Carrier Detect. */
	port_fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (port_fd == -1) {
		lprintf("Pup says: \"Can't open serial port %s: %s\"\r\n", dev, strerror(errno));
		lprintf("          (Use \"L\" to login locally.)\r\n");
		return;
	}
	if (tcgetattr(port_fd, &tios) == -1) {
		lprintf("Pup says: \"%s is not a serial port: %s\"\r\n", dev, strerror(errno));
		close(port_fd);
		port_fd = -1;
		return;
	}
	cfmakeraw(&tios);
	tios.c_cflag |= CREAD | CLOCAL | HUPCL;	/* we watch CD ourselves */
	if (serial_rtscts) tios.c_cflag |= CRTSCTS;
	else tios.c_cflag &= ~CRTSCTS;
	tios.c_cc[VMIN] = 0;
	tios.c_cc[VTIME] = 0;
	tcsetattr(port_fd, TCSANOW, &tios);
	lprintf("Pup says: \"Using serial port %s\"\r\n", dev);

	baud(pup.maxbaud);
	raise_dtr();
}

void uninit(void)
{
	reset_clk();
	if (port_fd != -1) {
		lower_dtr();
		if (close(port_fd) == -1)
			lprintf("Closing serial port: %s\r\n", strerror(errno));
		port_fd = -1;
	}
}

void baud(int datarate)
{
	struct termios tios;
	speed_t code;

	if (port_fd == -1) return;
	if (tcgetattr(port_fd, &tios) == -1) return;

	switch (datarate) {
		case 50: code = B50; break;
		case 75: code = B75; break;
		case 110: code = B110; break;
		case 134: code = B134; break;
		case 150: code = B150; break;
		case 200: code = B200; break;
		case 300: code = B300; break;
		case 600: code = B600; break;
		case 1200: code = B1200; break;
		case 1800: code = B1800; break;
		case 2400: code = B2400; break;
		case 4800: code = B4800; break;
		case 9600: code = B9600; break;
		case 19200: code = B19200; break;
		case 38400: code = B38400; break;
		case 57600: code = B57600; break;
		case 115200: code = B115200; break;
		default:
			lprintf("Pup says: \"Odd baud rate %d, using 9600\"\r\n", datarate);
			code = B9600;
			break;
	}
	cfsetispeed(&tios, code);
	cfsetospeed(&tios, code);
	tcsetattr(port_fd, TCSADRAIN, &tios);
}

/* Return TRUE if a character is available to be read from the modem. */

int _mconstat(void)
{
	unsigned char c;
	ssize_t n;

	if (next_char != -1) return 1;
	if (port_fd == -1) return 0;

	n = read(port_fd, &c, 1);
	if (n == 1) {
		next_char = c;
		return 1;
	}
	return 0;
}

/* Return the next available character from the modem. */

unsigned char _mconin(void)
{
	int c;

	if (!_mconstat()) return 0;
	c = next_char;
	next_char = -1;
	return (unsigned char) c;
}

/* Write a character to the modem. */

void _mconout(char c)
{
	if (port_fd == -1) return;
	if (write_all(port_fd, (unsigned char *) &c, 1) == -1)
		lprintf("Writing to serial port: %s\r\n", strerror(errno));
}

/* Translate the PUP.SET cd-bit (a bit in the IBM PC async card's Modem
Status Register) into the Linux modem line. 0 means "ignore carrier", ie.
a direct (null modem) connection. */

static int cd_mask(void)
{
	int m = 0;

	if (cd_bit & 0x80) m |= TIOCM_CAR;	/* DCD */
	if (cd_bit & 0x40) m |= TIOCM_RNG;	/* RI */
	if (cd_bit & 0x20) m |= TIOCM_DSR;	/* DSR */
	if (cd_bit & 0x10) m |= TIOCM_CTS;	/* CTS */
	return m;
}

/* Return true if modem is connected. */

int _cd(void)
{
	int status, mask;

	if (port_fd == -1) return 0;
	mask = cd_mask();
	if (mask == 0) return 1;		/* no carrier detect wired */
	if (ioctl(port_fd, TIOCMGET, &status) == -1) return 0;
	return (status & mask) != 0;
}

void lower_dtr(void)
{
	int flag = TIOCM_DTR;

	if (port_fd != -1) ioctl(port_fd, TIOCMBIC, &flag);
}

void raise_dtr(void)
{
	int flag = TIOCM_DTR;

	if (port_fd != -1) ioctl(port_fd, TIOCMBIS, &flag);
}

/* Return true if characters are still waiting to go out. */

int _mbusy(void)
{
	int n = 0;

	if (port_fd == -1) return 0;
	if (ioctl(port_fd, TIOCOUTQ, &n) == -1) return 0;
	return n > 0;
}

/* Wait up to ms milliseconds for a character from the modem. */

int _mwait(long ms)
{
	if (_mconstat()) return 1;
	if (port_fd == -1) {
		wait_fds(-1, -1, ms);
		return 0;
	}
	wait_fds(port_fd, -1, ms);
	return _mconstat();
}

/* Nothing to do; serial ports are always 8 bit clean. */

void _mrawmode(int on)
{
	(void) on;
}

int _mopen(void)
{
	return port_fd != -1;
}

/* Wait for something from the modem or the local keyboard. */

void idle_wait(long ms)
{
	if (next_char != -1) return;
	wait_fds(port_fd, lcon_fd(), ms);
}

#endif /* PUP_SERIAL */

#ifdef PUP_NET
/* ================================================================== */
/*                                                                    */
/*  NETWORK DRIVER: SSH, TELNET, STDIO                                */
/*                                                                    */
/* ================================================================== */

/* Telnet protocol, RFC 854 and friends */

#define T_SE	240
#define T_NOP	241
#define T_DM	242
#define T_BRK	243
#define T_IP	244
#define T_AO	245
#define T_AYT	246
#define T_EC	247
#define T_EL	248
#define T_GA	249
#define T_SB	250
#define T_WILL	251
#define T_WONT	252
#define T_DO	253
#define T_DONT	254
#define T_IAC	255

#define O_BINARY_OPT	0
#define O_ECHO_OPT	1
#define O_SGA_OPT	3

static int in_fd = -1;		/* caller input */
static int out_fd = -1;		/* caller output */
static int telnet;		/* 1 == do telnet protocol */
static int rawmode;		/* 1 == binary transfer in progress */
static volatile sig_atomic_t lost = 1;	/* 1 == "carrier" lost */

static int tty_saved;		/* 1 == restore the tty when done */
static struct termios tty_tios;	/* how the tty was */

static unsigned char queue[2048];	/* cooked input ring buffer */
static unsigned qhead, qtail;

static int tn_state;		/* telnet input state machine */
static int last_cr;		/* last character was a CR */
static unsigned char us[256];	/* we said WILL for this option */
static unsigned char him[256];	/* we said DO for this option */

static void on_hangup(int sig)
{
	(void) sig;
	lost = 1;
}

static void tn_send(int cmd, int opt)
{
	unsigned char b[3];

	b[0] = T_IAC; b[1] = (unsigned char) cmd; b[2] = (unsigned char) opt;
	if (!lost && (write_all(out_fd, b, 3) == -1)) lost = 1;
}

/* Put a character in the input queue. When not doing a binary transfer,
a CR LF or CR NUL pair (what telnet clients send for Enter) becomes a
single CR, and a lone LF (netcat, etc) becomes CR. */

static void deliver(unsigned char c)
{
	if (!rawmode) {
		if (last_cr && ((c == LF) || (c == NUL))) {
			last_cr = 0;
			return;
		}
		last_cr = (c == CR);
		if (c == LF) c = CR;
	}
	if (((qhead + 1) % sizeof(queue)) != qtail) {
		queue[qhead] = c;
		qhead = (qhead + 1) % sizeof(queue);
	}
}

/* Handle a telnet option request from the client. We want to do the
echoing (WILL ECHO), no go-aheads (SGA) and 8 bit data (BINARY); we
refuse everything else. Only reply to changes, to avoid loops. */

static void tn_option(int cmd, int opt)
{
	int ok_us = (opt == O_ECHO_OPT) || (opt == O_SGA_OPT) || (opt == O_BINARY_OPT);
	int ok_him = (opt == O_SGA_OPT) || (opt == O_BINARY_OPT);

	switch (cmd) {
		case T_DO:
			if (ok_us) {
				if (!us[opt]) { us[opt] = 1; tn_send(T_WILL, opt); }
			} else tn_send(T_WONT, opt);
			break;
		case T_DONT:
			if (us[opt]) { us[opt] = 0; tn_send(T_WONT, opt); }
			break;
		case T_WILL:
			if (ok_him) {
				if (!him[opt]) { him[opt] = 1; tn_send(T_DO, opt); }
			} else tn_send(T_DONT, opt);
			break;
		case T_WONT:
			if (him[opt]) { him[opt] = 0; tn_send(T_DONT, opt); }
			break;
	}
}

/* Run incoming bytes through the telnet state machine. */

static void tn_input(unsigned char c)
{
	enum { DATA, IAC, OPT, SB, SBIAC };
	static int cmd;

	if (!telnet) {
		deliver(c);
		return;
	}
	switch (tn_state) {
		case DATA:
			if (c == T_IAC) tn_state = IAC;
			else deliver(c);
			break;
		case IAC:
			tn_state = DATA;
			switch (c) {
				case T_IAC: deliver(c); break;	/* escaped 0xff */
				case T_WILL: case T_WONT: case T_DO: case T_DONT:
					cmd = c; tn_state = OPT; break;
				case T_SB: tn_state = SB; break;
				case T_IP: case T_BRK:
					deliver(ETX); break;	/* interrupt == ^C */
				case T_EC: deliver(BS); break;
				case T_EL: deliver(CAN); break;
				default: break;			/* NOP, GA, etc */
			}
			break;
		case OPT:
			tn_option(cmd, c);
			tn_state = DATA;
			break;
		case SB:				/* ignore subnegotiation */
			if (c == T_IAC) tn_state = SBIAC;
			break;
		case SBIAC:
			tn_state = (c == T_SE) ? DATA : SB;
			break;
	}
}

/* Read whatever is waiting on the connection, without blocking. */

static void fill(void)
{
	unsigned char buf[512];
	struct pollfd p;
	ssize_t n, i;

	if (lost || (in_fd == -1)) return;
	p.fd = in_fd; p.events = POLLIN; p.revents = 0;
	if (poll(&p, 1, 0) <= 0) return;
	if (!(p.revents & (POLLIN | POLLHUP | POLLERR))) return;

	/* Don't read more than will fit in the queue */
	n = (ssize_t) ((qtail + sizeof(queue) - qhead - 1) % sizeof(queue));
	if (n <= 0) return;
	if (n > (ssize_t) sizeof(buf)) n = sizeof(buf);

	n = read(in_fd, buf, (size_t) n);
	if (n == 0) {				/* EOF: they hung up */
		lost = 1;
	} else if (n < 0) {
		if ((errno != EINTR) && (errno != EAGAIN)) lost = 1;
	} else {
		for (i = 0; i < n; i++) tn_input(buf[i]);
	}
}

/* Attach a caller. infd/outfd may be the same (a socket). If telnet is
true, do telnet option negotiation. If the input is a terminal (ssh) put
it in raw mode; Pup does its own echoing and line editing. */

void net_session(int infd, int outfd, int tn)
{
	struct sigaction sa;
	struct termios t;

	in_fd = infd;
	out_fd = outfd;
	telnet = tn;
	rawmode = 0;
	qhead = qtail = 0;
	tn_state = 0;
	last_cr = 0;
	memset(us, 0, sizeof(us));
	memset(him, 0, sizeof(him));
	lost = 0;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_hangup;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGHUP, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	tty_saved = 0;
	if (isatty(in_fd) && (tcgetattr(in_fd, &tty_tios) == 0)) {
		tty_saved = 1;
		t = tty_tios;
		cfmakeraw(&t);
		t.c_cc[VMIN] = 1;
		t.c_cc[VTIME] = 0;
		tcsetattr(in_fd, TCSANOW, &t);
	}

	if (telnet) {
		us[O_ECHO_OPT] = 1;   tn_send(T_WILL, O_ECHO_OPT);
		us[O_SGA_OPT] = 1;    tn_send(T_WILL, O_SGA_OPT);
		him[O_SGA_OPT] = 1;   tn_send(T_DO, O_SGA_OPT);
		us[O_BINARY_OPT] = 1; tn_send(T_WILL, O_BINARY_OPT);
		him[O_BINARY_OPT] = 1; tn_send(T_DO, O_BINARY_OPT);
	}
	datarate = linkrate = 57600;	/* for download time estimates */
}

void init(void)
{
	scrinit();
}

static void restore_tty(void)
{
	if (tty_saved) {
		tcsetattr(in_fd, TCSADRAIN, &tty_tios);
		tty_saved = 0;
	}
}

void uninit(void)
{
	discon();
}

/* Hang up on the caller. */

void discon(void)
{
	if (in_fd == -1) return;
	restore_tty();
	if (out_fd != -1) {
		int sock = 0;
		socklen_t len = sizeof(sock);
		/* For a socket, shutdown() makes sure the other end sees the
		disconnect even though we (or a parent) still hold it open. */
		if (getsockopt(out_fd, SOL_SOCKET, SO_TYPE, &sock, &len) == 0)
			shutdown(out_fd, SHUT_RDWR);
	}
	lost = 1;
	limit = 0;
}

void baud(int datarate)
{
	(void) datarate;
}

int _mconstat(void)
{
	if (qhead == qtail) fill();
	return qhead != qtail;
}

unsigned char _mconin(void)
{
	unsigned char c;

	if (!_mconstat()) return 0;
	c = queue[qtail];
	qtail = (qtail + 1) % sizeof(queue);
	return c;
}

void _mconout(char c)
{
	unsigned char b[2];
	size_t n = 1;

	if (lost || (out_fd == -1)) return;
	b[0] = b[1] = (unsigned char) c;
	if (telnet && (b[0] == T_IAC)) n = 2;	/* escape 0xff */
	if (write_all(out_fd, b, n) == -1) lost = 1;
}

int _cd(void)
{
	if (!lost && (qhead == qtail)) fill();	/* notice EOF */
	return !lost;
}

void lower_dtr(void)
{
	discon();
}

void raise_dtr(void)
{
}

int _mbusy(void)
{
	return 0;
}

int _mwait(long ms)
{
	if (_mconstat()) return 1;
	if (lost) {
		wait_fds(-1, -1, ms);
		return 0;
	}
	wait_fds(in_fd, -1, ms);
	return _mconstat();
}

/* During XMODEM transfers every byte counts: no CR/LF fiddling. */

void _mrawmode(int on)
{
	rawmode = on;
	last_cr = 0;
}

void idle_wait(long ms)
{
	_mwait(ms);
}

int _mopen(void)
{
	return !lost;
}

#endif /* PUP_NET */
