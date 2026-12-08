#pragma once
#include "puppy.h"

char *strfnd(char *string, char *pattern);
int getinfo(char *name, int n, struct _fileinfo *fileinfo);
int badname(char *name);
void close_up(void);
int lconin(void);
char keyhit(void);
void lconout(char c);

/* Local (sysop) console */

void lcon_init(const char *logfile);	/* set up the local console */
void lcon_restore(void);		/* put the terminal back */
int lcon_fd(void);			/* fd to poll for local keys, or -1 */
int kbd_wait(long ms);			/* wait for a local key */
void lputs(const char *s);		/* message to the sysop */
void lprintf(const char *fmt, ...)
#ifdef __GNUC__
	__attribute__((format(printf, 1, 2)))
#endif
	;
