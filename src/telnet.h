#pragma once
#include <stddef.h>

/*
	Telnet protocol and input "cooking" for the network version of
	Puppy. Shared by the Linux and Win32 drivers. The driver feeds raw
	bytes from the connection in with tn_input(); Pup reads cooked
	characters out with tn_avail()/tn_get().

	When telnet is on, option negotiation is handled (we WILL ECHO, SGA
	and BINARY, we DO SGA and BINARY, everything else is refused) and
	IAC sequences are removed. Unless a binary file transfer is going on,
	CR LF and CR NUL become CR, and a lone LF becomes CR.
*/

typedef void (*tn_sendfn)(const unsigned char *buf, size_t n);

void tn_reset(int telnet, tn_sendfn send);	/* new connection */
void tn_start(void);			/* send our option requests */
void tn_input(unsigned char c);		/* a raw byte from the caller */
int tn_avail(void);			/* true if a cooked char is ready */
unsigned char tn_get(void);		/* get a cooked char */
unsigned tn_room(void);			/* free space in the input queue */
void tn_rawmode(int on);		/* 1 == binary transfer */
size_t tn_escape(unsigned char c, unsigned char out[2]); /* for output */
