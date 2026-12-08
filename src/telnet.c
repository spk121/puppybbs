/*
	Telnet protocol (RFC 854, 856, 857, 858) and input cooking for the
	network version of Puppy. See telnet.h.
*/
#include <string.h>
#include "ascii.h"
#include "telnet.h"

#define T_SE	240
#define T_BRK	243
#define T_IP	244
#define T_EC	247
#define T_EL	248
#define T_SB	250
#define T_WILL	251
#define T_WONT	252
#define T_DO	253
#define T_DONT	254
#define T_IAC	255

#define OPT_BINARY	0
#define OPT_ECHO	1
#define OPT_SGA		3

static int telnet;		/* 1 == do telnet protocol */
static tn_sendfn sendfn;	/* how to send replies */
static int rawmode;		/* 1 == binary transfer in progress */

static unsigned char queue[2048];	/* cooked input ring buffer */
static unsigned qhead, qtail;

static int state;		/* input state machine */
static int cmd;			/* WILL/WONT/DO/DONT being received */
static int last_cr;		/* last character was a CR */
static unsigned char us[256];	/* we said WILL for this option */
static unsigned char him[256];	/* we said DO for this option */

enum { S_DATA, S_IAC, S_OPT, S_SB, S_SBIAC };

void tn_reset(int tn, tn_sendfn send)
{
	telnet = tn;
	sendfn = send;
	rawmode = 0;
	qhead = qtail = 0;
	state = S_DATA;
	last_cr = 0;
	memset(us, 0, sizeof(us));
	memset(him, 0, sizeof(him));
}

static void tn_send(int c, int opt)
{
	unsigned char b[3];

	b[0] = T_IAC; b[1] = (unsigned char) c; b[2] = (unsigned char) opt;
	if (sendfn) sendfn(b, 3);
}

void tn_start(void)
{
	if (!telnet) return;
	us[OPT_ECHO] = 1;    tn_send(T_WILL, OPT_ECHO);
	us[OPT_SGA] = 1;     tn_send(T_WILL, OPT_SGA);
	him[OPT_SGA] = 1;    tn_send(T_DO, OPT_SGA);
	us[OPT_BINARY] = 1;  tn_send(T_WILL, OPT_BINARY);
	him[OPT_BINARY] = 1; tn_send(T_DO, OPT_BINARY);
}

unsigned tn_room(void)
{
	return (unsigned) ((qtail + sizeof(queue) - qhead - 1) % sizeof(queue));
}

int tn_avail(void)
{
	return qhead != qtail;
}

unsigned char tn_get(void)
{
	unsigned char c;

	if (qhead == qtail) return 0;
	c = queue[qtail];
	qtail = (qtail + 1) % sizeof(queue);
	return c;
}

void tn_rawmode(int on)
{
	rawmode = on;
	last_cr = 0;
}

/* Escape a character for output; returns the number of bytes. */

size_t tn_escape(unsigned char c, unsigned char out[2])
{
	out[0] = out[1] = c;
	return (telnet && (c == T_IAC)) ? 2 : 1;
}

/* Put a character in the input queue, cooking CR/LF unless binary. */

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

/* Handle an option request from the client. Only reply to changes, so
we don't loop. */

static void option(int c, int opt)
{
	int ok_us = (opt == OPT_ECHO) || (opt == OPT_SGA) || (opt == OPT_BINARY);
	int ok_him = (opt == OPT_SGA) || (opt == OPT_BINARY);

	switch (c) {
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

void tn_input(unsigned char c)
{
	if (!telnet) {
		deliver(c);
		return;
	}
	switch (state) {
		case S_DATA:
			if (c == T_IAC) state = S_IAC;
			else deliver(c);
			break;
		case S_IAC:
			state = S_DATA;
			switch (c) {
				case T_IAC: deliver(c); break;	/* escaped 0xff */
				case T_WILL: case T_WONT: case T_DO: case T_DONT:
					cmd = c; state = S_OPT; break;
				case T_SB: state = S_SB; break;
				case T_IP: case T_BRK:
					deliver(ETX); break;	/* interrupt == ^C */
				case T_EC: deliver(BS); break;
				case T_EL: deliver(CAN); break;
				default: break;			/* NOP, GA, etc */
			}
			break;
		case S_OPT:
			option(cmd, c);
			state = S_DATA;
			break;
		case S_SB:				/* ignore subnegotiation */
			if (c == T_IAC) state = S_SBIAC;
			break;
		case S_SBIAC:
			state = (c == T_SE) ? S_DATA : S_SB;
			break;
	}
}
