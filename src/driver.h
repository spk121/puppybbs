#pragma once
#include <stdint.h>

/*
	Puppy's hardware driver interface.

	Puppy can be built one of two ways, picked at compile time:

	PUP_SERIAL	The classic dial-up BBS. Talks to a Hayes compatible
			modem on a serial port (/dev/ttyS0, /dev/ttyUSB0 ...,
			or COM1, COM2 ... on Windows),
			watches Carrier Detect, drops DTR to hang up, and
			answers the phone when it RINGs. The sysop console is
			the terminal Puppy was started from.

	PUP_NET		A network BBS. The caller is on a file descriptor:
			stdin/stdout (run it from sshd, inetd, xinetd,
			systemd socket activation, socat ...) or a TCP socket
			from Puppy's own built-in telnet listener. "Carrier"
			is the connection; hanging up closes it. Telnet
			option negotiation is handled when the caller is on
			a socket.

	The upper layers (modemio.c and up) are the same for both; they only
	use the functions declared here. driver.c implements them for Linux,
	driver-win32.c for Windows (where the network version runs its
	telnet listener with a thread per caller instead of fork()).
*/

#if !defined(PUP_SERIAL) && !defined(PUP_NET)
#define PUP_SERIAL 1
#endif
#if defined(PUP_SERIAL) && defined(PUP_NET)
#error "Define only one of PUP_SERIAL or PUP_NET"
#endif

/* Standard Fido driver parameters. These must be static variables. These
are assumed to be set properly by init() in the hardware specific driver. */

/* CRT variables */

extern unsigned cols;		/* number of CRT columns */
extern unsigned lines;		/* number of CRT lines, total */
extern unsigned top;		/* first line NUMBER */
extern unsigned bottom;		/* bottom line NUMBER */

extern char ulcorner;		/* graphic characters for boxes */
extern char urcorner;
extern char llcorner;
extern char lrcorner;
extern char vertbar;
extern char horizbar;
extern char graph_on[80];		/* enable graphics */
extern char graph_off[80];	/* disable graphics */

/* Modem variables */

extern uint16_t cd_bit;	/* bit to test for Carrier Detect, */
extern uint16_t iodev;		/* serial channel number */

/* Time stuff. The MSDOS driver had a timer interrupt counting
milliseconds; this uses the monotonic system clock. */

long clk_ms(void);		/* milliseconds, monotonic, arbitrary origin */
int clk_minutes(void);		/* minutes since clr_clk() */
void clr_clk(void);		/* reset the session clock */
void set_clk(void);		/* install clock (start of program) */
void reset_clk(void);		/* remove clock (end of program) */

/* Line ("modem") driver */

void scrinit(void);
void init(void);		/* open the line */
void uninit(void);		/* close the line */
void baud(int rate);		/* set the line baud rate */
int _mconstat(void);		/* true if a character is available */
unsigned char _mconin(void);	/* get a character (check _mconstat first) */
void _mconout(char c);		/* output a character */
int _cd(void);			/* true if carrier present / still connected */
void lower_dtr(void);		/* hang up */
void raise_dtr(void);
int _mbusy(void);		/* true if output is still being sent */
int _mwait(long ms);		/* wait up to ms for input; true if some */
void _mrawmode(int on);		/* 1 == 8 bit binary file transfer */
void idle_wait(long ms);	/* wait for line input or a local key */
int _mopen(void);		/* true if the line is open */

#ifdef PUP_SERIAL
extern char serial_device[];	/* -d option, overrides PUP.SET */
extern int serial_rtscts;	/* -f option, RTS/CTS flow control */
#endif

#ifdef PUP_NET
#ifdef _WIN32
void net_session_sock(uintptr_t sock, int telnet); /* caller on a socket */
void net_session_stdio(int telnet);	/* caller on stdin/stdout */
void net_end(void);		/* clean up after a caller */
#else
void net_session(int infd, int outfd, int telnet); /* attach caller */
#endif
void discon(void);		/* close the connection */
#endif
