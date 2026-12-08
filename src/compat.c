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
#include <windows.h>
#include <io.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#else
#define _DEFAULT_SOURCE 1
#include <time.h>
#include <unistd.h>
#endif
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include "compat.h"

/*
	Replacements for MSDOS / Lattice C library functions.

	The file functions keep a record of every handle they open, so
	that close_up() can close whatever was left open when a caller is
	disconnected in the middle of something (the old MSDOS version just
	closed handles 6 - 20, which on a Unix box would also close the serial
	port, the network socket, log files, etc.)
*/

#define MAXFD 1024
static unsigned char fd_open[MAXFD];

static int track(int fd)
{
	if ((fd >= 0) && (fd < MAXFD)) fd_open[fd]= 1;
	return(fd);
}

/* Close every file opened by xopen()/xcreat() that is still open. */

void xclose_all(void)
{
	int i;

	for (i= 0; i < MAXFD; i++) {
		if (fd_open[i]) xclose(i);
	}
}

/* Lattice's allmem()/sizmem()/getmem() grabbed all of available memory
as one pool. Here we just pretend there is a megabyte. */

static long mempool_size = 1024L * 1024L;
static long mempool_alloc;

/* allmem() allocated all available memory as a pool to be used by the
 * special allocator getmem(). Returned -1 on failure, 0 on success. */
int allmem(void)
{
	mempool_alloc = mempool_size;
	return 0;
}

/* sizmem() returned the number of unallocated bytes in the memory pool
 * allocated by allmem() and used by getmem(). */
long sizmem(void)
{
	return mempool_alloc;
}

/* getmem() returned a memory block from the special memory pool created by
 * allmem(), or NULL on failure. The memory is zeroed. */
char *getmem(unsigned n)
{
	char *ret;

	if (mempool_alloc < (long) n)
		return NULL;
	ret = calloc(1, n);
	if (ret != NULL)
		mempool_alloc -= n;
	return ret;
}

int xaccess(const char *filename, int how)
{
#ifdef _WIN32
	return _access(filename, how);
#else
	return access(filename, how);
#endif
}

int xclose(int filedes)
{
	if (filedes < 0)
		return -1;
	if (filedes < MAXFD)
		fd_open[filedes] = 0;
#ifdef _WIN32
	return _close(filedes);
#else
	return close(filedes);
#endif
}

int xcreat(const char *filename, int mode)
{
#ifdef _WIN32
	return track(_open(filename, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, mode));
#else
	return track(creat(filename, (mode_t) mode));
#endif
}

int xopen2(const char *filename, int flags)
{
#ifdef _WIN32
	return track(_open(filename, flags | _O_BINARY));
#else
	return track(open(filename, flags));
#endif
}

int xopen3(const char *filename, int flags, int mode)
{
#ifdef _WIN32
	return track(_open(filename, flags | _O_BINARY, mode));
#else
	return track(open(filename, flags, (mode_t) mode));
#endif
}

/* Open a file, ignoring the case of the name part. The MSDOS file system
didn't care if you asked for "welcome.pup" or "WELCOME.PUP"; Unix does.
Try the name as given, then the name part in upper, then lower case. */

int xopen_ci(const char *filename, int flags)
{
	char buf[256];
	char *name, *p;
	int f, pass;

	f = xopen2(filename, flags);
	if ((f != -1) || (strlen(filename) >= sizeof(buf)))
		return f;

	for (pass = 0; pass < 2; pass++) {
		strcpy(buf, filename);
		name = buf;
		for (p = buf; *p; p++) {	/* find the name part */
			if ((*p == '/') || (*p == '\\') || (*p == ':'))
				name = p + 1;
		}
		for (p = name; *p; p++)
			*p = pass ? tolower((unsigned char) *p)
				  : toupper((unsigned char) *p);
		f = xopen2(buf, flags);
		if (f != -1)
			break;
	}
	return f;
}

int xread(int filedes, void *buffer, unsigned int size)
{
	if (filedes < 0)
		return -1;
#ifdef _WIN32
	return _read(filedes, buffer, size);
#else
	return (int) read(filedes, buffer, (size_t) size);
#endif
}

int xwrite(int filedes, const void *buffer, unsigned int size)
{
	if (filedes < 0)
		return -1;
#ifdef _WIN32
	return _write(filedes, buffer, size);
#else
	return (int) write(filedes, buffer, (size_t) size);
#endif
}

long xseek(int filedes, long offset, int origin)
{
	if (filedes < 0)
		return -1;
#ifdef _WIN32
	return _lseek(filedes, offset, origin);
#else
	return (long) lseek(filedes, (off_t) offset, origin);
#endif
}

/* Sleep for ms milliseconds. */

void msleep(long ms)
{
	if (ms <= 0) return;
#ifdef _WIN32
	Sleep((DWORD) ms);
#else
	{
	struct timespec ts;
	ts.tv_sec = ms / 1000L;
	ts.tv_nsec = (ms % 1000L) * 1000000L;
	while ((nanosleep(&ts, &ts) == -1) && (ts.tv_sec || ts.tv_nsec));
	}
#endif
}

/* A small getopt(): single letter options, "x:" takes an argument,
stops at the first non-option or "--". */

char *pup_optarg;
int pup_optind = 1;

int pup_getopt(int argc, char **argv, const char *opts)
{
	static int pos = 1;		/* position within argv[pup_optind] */
	const char *o;
	char *arg;
	int c;

	pup_optarg = NULL;
	if (pup_optind >= argc) return -1;
	arg = argv[pup_optind];
	if (pos == 1) {
		if ((arg[0] != '-') || (arg[1] == '\0')) return -1;
		if (strcmp(arg, "--") == 0) {
			pup_optind++;
			return -1;
		}
	}
	c = (unsigned char) arg[pos++];
	o = strchr(opts, c);
	if ((o == NULL) || (c == ':')) {
		if (arg[pos] == '\0') { pup_optind++; pos = 1; }
		return '?';
	}
	if (o[1] == ':') {			/* takes an argument */
		if (arg[pos] != '\0') pup_optarg = &arg[pos];
		else if (pup_optind + 1 < argc) pup_optarg = argv[++pup_optind];
		else {
			pup_optind++; pos = 1;
			return '?';
		}
		pup_optind++; pos = 1;
	} else if (arg[pos] == '\0') {
		pup_optind++; pos = 1;
	}
	return c;
}
