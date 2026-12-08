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
#include <io.h>
#include <sys/utime.h>
#else
#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1		/* FNM_CASEFOLD */
#include <dirent.h>
#include <fnmatch.h>
#include <sys/time.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "ms-asm.h"

/*
	C replacements for the routines that were in MS-ASM.ASM.
*/

/* MS-DOS 16-bit time:
   Bits 0-4: seconds divided by 2
   Bits 5-10: Minutes 0 to 59
   Bits 11-15: Hour 0 to 23
*/
static uint16_t dos_time(const struct tm *tt)
{
	return (uint16_t) ((tt->tm_sec / 2) | (tt->tm_min << 5) | (tt->tm_hour << 11));
}

/* MS-DOS 16-bit date:
  Bits 0-4 day of month 1-31
  Bits 5-8 Month with 1 = January, 2 = February, etc
  Bits 9-15 Years - 1980
*/
static uint16_t dos_date(const struct tm *tt)
{
	int y = tt->tm_year - 80;

	if (y < 0) y = 0;
	return (uint16_t) (tt->tm_mday | ((tt->tm_mon + 1) << 5) | (y << 9));
}

uint16_t gtime(void)
{
	time_t now = time(NULL);
	return dos_time(localtime(&now));
}

uint16_t gdate(void)
{
	time_t now = time(NULL);
	return dos_date(localtime(&now));
}

/* Convert 4 bytes, LSB first (MSDOS long), to a long. */

long _ctol(const void *pos)
{
	const unsigned char *p = pos;

	return (long) (int32_t) ((uint32_t) p[0] | ((uint32_t) p[1] << 8) |
		((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24));
}

/* CRC-16/XMODEM: polynomial 0x1021, initial value 0. The sender sends the
CRC high byte first; the receiver runs the data and both CRC bytes through
updcrc() and gets 0 if the block is good. */

static uint16_t _crc;

void clrcrc(void)
{
	_crc = 0;
}

void updcrc(char c)
{
	int i;

	_crc ^= (uint16_t) ((unsigned char) c) << 8;
	for (i = 0; i < 8; i++) {
		if (_crc & 0x8000) _crc = (uint16_t) ((_crc << 1) ^ 0x1021);
		else _crc = (uint16_t) (_crc << 1);
	}
}

unsigned fincrc(void)
{
	return _crc;
}

/* Return non-zero if the CRC is bad. */

int chkcrc(void)
{
	return _crc != 0;
}

/* This is analagous to the old MS-DOS INT 21,4Eh and INT 21,4Fh "find
first" and "find next" calls. pathname may contain the usual * and ?
wildcards in the file name part; matching ignores case, like MSDOS did.
Only regular files whose names fit the 8.3-ish 12 character name field
are returned. n is 0 for the first call, then 1, 2 ... for the rest.
Returns 1 if a file was found (xfbuf filled in), else 0.

The matches are all collected on the n == 0 call. */

struct found {
	char name[13];
	long size;
	uint16_t time, date;
};

static struct found *found;	/* files from the last search */
static int nfound;

static int cmpfound(const void *a, const void *b)
{
	return strcmp(((const struct found *) a)->name, ((const struct found *) b)->name);
}

static void add_found(const char *name, long size, uint16_t date, uint16_t time)
{
	struct found *nf;

	nf = realloc(found, sizeof(struct found) * (size_t) (nfound + 1));
	if (nf == NULL) return;
	found = nf;
	strcpy(found[nfound].name, name);	/* (checked <= 12 chars) */
	found[nfound].size = size;
	found[nfound].date = date;
	found[nfound].time = time;
	nfound++;
}

#ifdef _WIN32

static void search(char *pathname)
{
	WIN32_FIND_DATAA fd;
	HANDLE h;
	FILETIME local;
	WORD d, t;

	h = FindFirstFileA(pathname, &fd);	/* Windows does the wildcards */
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE))
			continue;
		if ((fd.cFileName[0] == '.') || (strlen(fd.cFileName) > 12)) continue;
		d = t = 0;
		FileTimeToLocalFileTime(&fd.ftLastWriteTime, &local);
		FileTimeToDosDateTime(&local, &d, &t);
		add_found(fd.cFileName, (long) fd.nFileSizeLow, d, t);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

#else

static void search(char *pathname)
{
	char dir[256], path[512];
	const char *pattern;
	const char *slash;
	struct dirent *de;
	struct stat st;
	struct tm *tt;
	DIR *d;

	slash = strrchr(pathname, '/');
	if (slash) {
		size_t len = (size_t) (slash - pathname) + 1;
		if (len >= sizeof(dir)) return;
		memcpy(dir, pathname, len);
		dir[len] = '\0';
		pattern = slash + 1;
	} else {
		dir[0] = '\0';
		pattern = pathname;
	}

	d = opendir(*dir ? dir : ".");
	if (d == NULL) return;
	while ((de = readdir(d)) != NULL) {
		if (de->d_name[0] == '.') continue;
		if (strlen(de->d_name) > 12) continue;
		if (fnmatch(pattern, de->d_name, FNM_CASEFOLD) != 0) continue;
		snprintf(path, sizeof(path), "%s%s", dir, de->d_name);
		if ((stat(path, &st) != 0) || !S_ISREG(st.st_mode)) continue;
		tt = localtime(&st.st_mtime);
		add_found(de->d_name, (long) st.st_size, dos_date(tt), dos_time(tt));
	}
	closedir(d);
}

#endif

int _find(char *pathname, int n, struct _xfbuf *xfbuf)
{
	if (n == 0) {
		free(found);
		found = NULL;
		nfound = 0;
		search(pathname);
		if (nfound > 1) qsort(found, (size_t) nfound, sizeof(struct found), cmpfound);
	}
	if ((n < 0) || (n >= nfound)) return 0;

	memset(xfbuf->x, 0, sizeof(xfbuf->x));
	xfbuf->fsize = found[n].size;
	xfbuf->time = found[n].time;
	xfbuf->date = found[n].date;
	strcpy(xfbuf->name, found[n].name);
	return 1;
}

/* As far as I can tell, this sets (if op = 1) or gets
 * if (op = 0) the timestamp on the open file f,
 * where time is given as a 4-byte of 16-bit MS-DOS time
 * and 16-bit MS-DOS date.
 * 
 * It is used in xmodem.c to preserve the creation date
 * of files received via TELINK.
 * */
int _filetime(int op, int f, uint16_t *timedat)
{
	if (op == 1)
	{
		/* setting file time */
		struct tm brokentime;
		time_t timestamp;

		memset(&brokentime, 0, sizeof(brokentime));
		brokentime.tm_sec = 2 * (timedat[0] & 0x1f);
		brokentime.tm_min = (timedat[0] >> 5) & 0x3f;
		brokentime.tm_hour = (timedat[0] >> 11);
		brokentime.tm_mday = timedat[1] & 0x1f;
		brokentime.tm_mon = ((timedat[1] >> 5) & 0xf) - 1;
		brokentime.tm_year = (timedat[1] >> 9) + 80;
		brokentime.tm_isdst = -1;
		timestamp = mktime(&brokentime);
		if (timestamp == (time_t) -1) return 0;
#ifdef _WIN32
		{
		struct _utimbuf ut;
		ut.actime = timestamp;
		ut.modtime = timestamp;
		_futime(f, &ut);
		}
#else
		{
		struct timeval TVP[2];
		TVP[0].tv_sec = timestamp;
		TVP[0].tv_usec = 0;
		TVP[1].tv_sec = timestamp;
		TVP[1].tv_usec = 0;
		futimes(f, TVP);
		}
#endif
		return 1;
	}
	return 0;
}
