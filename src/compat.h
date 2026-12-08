#pragma once
/*
	Compatibility shims: things the MSDOS/Lattice C library used to
	provide, and thin wrappers around the POSIX (or Win32) file API.
*/
#ifdef _WIN32
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _CRT_NONSTDC_NO_DEPRECATE
#define _CRT_NONSTDC_NO_DEPRECATE
#endif
#include <io.h>
#include <string.h>
#else
#include <unistd.h>
#include <strings.h>
#endif
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <stdint.h>

#ifdef _WIN32
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#if defined(_MSC_VER) && !defined(__cplusplus)
#define inline __inline
#endif
#endif

/* Sleep for ms milliseconds. */
void msleep(long ms);

/* getopt(), which Windows doesn't have. */
extern char *pup_optarg;
extern int pup_optind;
int pup_getopt(int argc, char **argv, const char *opts);

/* Lattice's "allocate all of memory" allocator. */
int allmem(void);
long sizmem(void);	/* MSDOS */
char *getmem(unsigned n);	/* MSDOS */

#ifdef _WIN32
#define XS_IREAD (_S_IREAD)
#define XS_IWRITE (_S_IWRITE)
#define XO_CREAT (_O_CREAT)
#define XO_RDONLY (_O_RDONLY)
#define XO_RDWR (_O_RDWR)
#define XO_NOCTTY 0
#define XO_NONBLOCK 0
#else
#define XS_IREAD (S_IRUSR | S_IRGRP | S_IROTH)
#define XS_IWRITE (S_IWUSR)
#define XO_CREAT (O_CREAT)
#define XO_RDONLY (O_RDONLY)
#define XO_RDWR (O_RDWR)
#define XO_NOCTTY (O_NOCTTY)
#define XO_NONBLOCK (O_NONBLOCK)
#endif

/* Permissions for files Puppy creates (uploads, file lists, etc). */
#define XS_DEFAULT (XS_IREAD | XS_IWRITE)

int xaccess(const char *filename, int how);
int xclose(int filedes);
int xcreat(const char *filename, int mode);
int xopen2(const char *filename, int flags);
int xopen3(const char *filename, int flags, int mode);
int xopen_ci(const char *filename, int flags);
int xread(int filedes, void *buffer, unsigned int size);
int xwrite(int filedes, const void *buffer, unsigned int size);
long xseek(int filedes, long offset, int origin);
void xclose_all(void);
