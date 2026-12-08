#ifdef _WIN32
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>		/* (must come before puppy.h) */
#include <conio.h>
#include <io.h>
#else
#define _DEFAULT_SOURCE 1
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "compat.h"
#include "driver.h"
#include "ms-asm.h"
#include "ms-c.h"
#include "puppy.h"

/*

	MSDOS dependent C routines (now Linux dependent C routines)

	T. Jennings
	Fido Software
	164 Shipley
	San Francisco CA 94107
	(415)-764-1688

	(k) all rights reversed


char *strfnd(text,pattern)
		Search through the text for the specified pattern,
		return a pointer to the text if found else zero. This
		is a case insensitive match.

getinfo(filename,n,fileinfo)
		Returns specific information on the requested filename.
		This also is used for search first/next to locate a
		series of matching files, using the usual wildcards
		* and ?. The function returns 0 when no matching file
		is found.

		filename is a string specifying the file; it is fully
		qualified, ie. it has drive letter/pathname info in it.
		It may be in either upper or lower case.

		N is an integer that indicates which pass # this is. N is 0
		for the first time, and increments for each subsequent
		call.

		fileinfo is the structure defined in puppy.h that the
		information is returned in.

badname(s)	Returns true if the passed filename is not legal for
		this DOS: directories, devices, path names, etc.

close_up()	When carrier is lost (and we stack jump out) we gotta
		close any open files else the handles stay busy.

lconout(c)	Output a character to the local console.

lconin()	Get a character from the local keyboard.

keyhit()	Get a character from the local keyboard if one is
		available, else return 0.

lputs(s)	Messages for the sysop: the local console for the
lprintf(f,...)	serial version, a log file (if any) for the network
		version, whose stdout is likely the caller.
*/

char *strfnd(char *string, char *pattern)
{
	char *s,*p;

	while (1) {
		s= string; p= pattern;
		if ((*s == 0) || (*s == 26)) break;	/* NUL or ^Z is end */
		while (*p && (tolower((unsigned char)*s) == tolower((unsigned char)*p))) {
			++s; ++p;			/* mismatch or */
		}					/* end of pattern, */
		if (*p == 0) return(string);		/* found it! */
		++string;				/* next ... */
	}
	return NULL;
}

/* Get file info. */

int getinfo(char *name,  /* filename, */
	int n,               /* interation counter */
	struct _fileinfo *fileinfo)  /* returned file information */
{
	fileinfo->xfbuf.s_attrib= 0;		/* set search attribute */
	if (!_find(name,n,&fileinfo->xfbuf))	/* do the DOS thing, */
		return(0);			/* no matches */

	strcpy(fileinfo->name,fileinfo->xfbuf.name);
	fileinfo->size= fileinfo->xfbuf.fsize;	/* copy in the basic info */
	fileinfo->date= fileinfo->xfbuf.date;
	fileinfo->time= fileinfo->xfbuf.time;
	return(1);
}

#ifndef S_ISREG
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#endif

/* Return true if the name (without any extension) is an MSDOS/Windows
device: CON, NUL, COM1, etc. Opening "CON.TXT" on Windows opens the
console! */

static int devname(char *name)
{
	static const char *dev[] = { "CON", "PRN", "AUX", "NUL", "CLOCK$", NULL };
	char base[16];
	int i;

	for (i= 0; name[i] && (name[i] != '.') && (i < (int) sizeof(base) - 1); i++)
		base[i]= toupper((unsigned char) name[i]);
	base[i]= '\0';
	for (i= 0; dev[i]; i++)
		if (strcmp(base,dev[i]) == 0) return(1);
	if ((strlen(base) == 4) && isdigit((unsigned char) base[3]) &&
	    ((strncmp(base,"COM",3) == 0) || (strncmp(base,"LPT",3) == 0)))
		return(1);
	return(0);
}

/* Return true if this name is not OK as a plain file name: empty, a
directory or path ("..", "/etc/passwd", "C:\\" ...), longer than 8.3,
wildcards (including [...], which fnmatch() would expand), control characters,
device names, one of Puppy's own files, or something that exists but
isn't a regular file. */

int badname(char *name)
{
	struct stat st;
	char *p;

	if (*name == '\0') return(1);
	if (*name == '.') return(1);		/* directory, hidden */
	if (strlen(name) > 12) return(1);	/* 8.3: _find() can't see it */
	for (p= name; *p; p++) {
		if ((*p == '/') || (*p == '\\') || (*p == ':')) return(1);
		if (((unsigned char) *p < ' ') || ((unsigned char) *p >= 0x7f)) return(1);
		if (strchr("*?[]\"<>|", *p)) return(1);	/* wildcards etc */
	}
	if (devname(name)) return(1);
	if (strncasecmp(name,"PUPPY.",6) == 0) return(1);
	if ((stat(name,&st) == 0) && !S_ISREG(st.st_mode)) return(1);
	return(0);
}

/* Since we may have been aborted at any point, we probably
had open files. Close everything opened through xopen()/xcreat(). */

void close_up(void)
{
	xclose_all();
}

/* ------------------------------------------------------------------ */
/* The local console                                                   */
/* ------------------------------------------------------------------ */

static FILE *lcon;		/* where sysop messages go, or NULL */

#if defined(PUP_SERIAL) && defined(_WIN32)

static HANDLE con_in = INVALID_HANDLE_VALUE;
static DWORD con_mode;
static int con_saved;

void lcon_restore(void)
{
	if (con_saved) {
		SetConsoleMode(con_in, con_mode);
		con_saved= 0;
	}
}

/* The sysop's console is the console window Puppy runs in. Turn off
line input, echo and Control-C handling: Pup wants the keys. */

void lcon_init(const char *logfile)
{
	(void) logfile;
	lcon= stdout;
	setvbuf(stdout, NULL, _IONBF, 0);
	_setmode(_fileno(stdout), _O_BINARY);	/* we send CR LF ourselves */

	con_in= GetStdHandle(STD_INPUT_HANDLE);
	if ((con_in != INVALID_HANDLE_VALUE) && GetConsoleMode(con_in, &con_mode)) {
		con_saved= 1;
		atexit(lcon_restore);
		SetConsoleMode(con_in, con_mode &
			~(ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT));
	}
}

int lcon_fd(void)
{
	return(-1);
}

/* If a key is hit, return the key, else 0. */

char keyhit(void)
{
	int c;

	if (! _kbhit()) return(0);
	c= _getch();
	if ((c == 0) || (c == 0xe0)) {		/* function/arrow key */
		_getch();			/* (ignore it) */
		return(0);
	}
	return((char) c);
}

/* Wait up to ms milliseconds for a local key. */

int kbd_wait(long ms)
{
	DWORD start= GetTickCount();

	while (! _kbhit()) {
		if ((long) (GetTickCount() - start) >= ms) return(0);
		Sleep(10);
	}
	return(1);
}

int lconin(void)
{
	char c;

	while (!(c= keyhit())) kbd_wait(1000);
	return((unsigned char) c);
}

void lconout(char c)
{
	putchar(c);
}

#elif defined(PUP_SERIAL)

static int kbd_fd = -1;		/* local keyboard, or -1 if none */
static int tios_saved;
static struct termios saved_tios;

void lcon_restore(void)
{
	if (tios_saved) {
		tcsetattr(STDIN_FILENO, TCSANOW, &saved_tios);
		tios_saved= 0;
	}
}

static void on_signal(int sig)
{
	lcon_restore();
	signal(sig, SIG_DFL);
	raise(sig);
}

/* The sysop's console is the terminal Puppy runs in. Put it in a raw-ish
mode: single keystrokes, no echo, ^C comes to us as a character. */

void lcon_init(const char *logfile)
{
	struct termios t;

	(void) logfile;
	lcon= stdout;
	setvbuf(stdout, NULL, _IONBF, 0);

	kbd_fd= STDIN_FILENO;
	if (isatty(STDIN_FILENO) && (tcgetattr(STDIN_FILENO, &saved_tios) == 0)) {
		tios_saved= 1;
		atexit(lcon_restore);
		signal(SIGTERM, on_signal);
		signal(SIGINT, on_signal);
		signal(SIGHUP, on_signal);
		t= saved_tios;
		t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
		t.c_iflag &= ~(ICRNL | INLCR | IGNCR | IXON);
		t.c_oflag &= ~ONLCR;		/* we send CR LF ourselves */
		t.c_cc[VMIN]= 1;
		t.c_cc[VTIME]= 0;
		tcsetattr(STDIN_FILENO, TCSANOW, &t);
	}
}

int lcon_fd(void)
{
	return(kbd_fd);
}

/* If a key is hit, return the key, else 0. */

char keyhit(void)
{
	struct pollfd p;
	unsigned char c;
	ssize_t n;

	if (kbd_fd == -1) return(0);
	p.fd= kbd_fd; p.events= POLLIN; p.revents= 0;
	if (poll(&p, 1, 0) <= 0) return(0);
	n= read(kbd_fd, &c, 1);
	if (n == 1) return((char) c);
	if ((n == 0) || ((errno != EINTR) && (errno != EAGAIN)))
		kbd_fd= -1;			/* EOF: no keyboard */
	return(0);
}

/* Wait up to ms milliseconds for a local key. */

int kbd_wait(long ms)
{
	struct pollfd p;

	if (kbd_fd == -1) {
		msleep(ms);
		return(0);
	}
	p.fd= kbd_fd; p.events= POLLIN; p.revents= 0;
	return(poll(&p, 1, (int) ms) > 0);
}

/* get a character from the console. */

int lconin(void)
{
	char c;

	while (!(c= keyhit())) {
		if (kbd_fd == -1) return(0);
		kbd_wait(1000);
	}
	return((unsigned char) c);
}

/* Type a character on the local console. */

void lconout(char c)
{
	putchar(c);
}

#else /* PUP_NET */

/* There's no local console: stdout is (probably) the caller. Sysop
messages go to the log file, if one was given. */

void lcon_init(const char *logfile)
{
	if (logfile == NULL) lcon= NULL;
	else if (strcmp(logfile, "-") == 0) lcon= stdout;
	else {
		lcon= fopen(logfile, "a");
		if (lcon == NULL)
			fprintf(stderr, "Can't open log file %s: %s\n", logfile, strerror(errno));
	}
	if (lcon) setvbuf(lcon, NULL, _IOLBF, 0);
}

void lcon_restore(void)
{
}

int lcon_fd(void)
{
	return(-1);
}

char keyhit(void)
{
	return(0);
}

int kbd_wait(long ms)
{
	msleep(ms);
	return(0);
}

int lconin(void)
{
	return(0);
}

void lconout(char c)
{
	(void) c;
}

#endif

/* Messages for the sysop. */

void lputs(const char *s)
{
	if (lcon == NULL) return;
	fputs(s, lcon);
	fflush(lcon);
}

void lprintf(const char *fmt, ...)
{
	va_list ap;

	if (lcon == NULL) return;
	va_start(ap, fmt);
	vfprintf(lcon, fmt, ap);
	va_end(ap);
	fflush(lcon);
}
