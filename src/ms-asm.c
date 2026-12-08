#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1		/* FNM_CASEFOLD */
#include <dirent.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/time.h>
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
Returns 1 if a file was found (xfbuf filled in), else 0. */

static char **found;		/* names from the last search */
static int nfound;
static char found_dir[256];

static int cmpstr(const void *a, const void *b)
{
	return strcmp(*(char * const *) a, *(char * const *) b);
}

int _find(char *pathname, int n, struct _xfbuf *xfbuf)
{
	char path[512];
	struct stat st;
	struct tm *tt;

	if (n == 0) {
		char pattern[256];
		const char *slash;
		DIR *d;
		struct dirent *de;
		int i;

		for (i = 0; i < nfound; i++) free(found[i]);
		free(found);
		found = NULL;
		nfound = 0;

		slash = strrchr(pathname, '/');
		if (slash) {
			size_t len = (size_t) (slash - pathname) + 1;
			if (len >= sizeof(found_dir)) return 0;
			memcpy(found_dir, pathname, len);
			found_dir[len] = '\0';
			slash++;
		} else {
			found_dir[0] = '\0';
			slash = pathname;
		}
		if (strlen(slash) >= sizeof(pattern)) return 0;
		strcpy(pattern, slash);

		d = opendir(*found_dir ? found_dir : ".");
		if (d == NULL) return 0;
		while ((de = readdir(d)) != NULL) {
			char **nf;
			if (de->d_name[0] == '.') continue;
			if (strlen(de->d_name) > 12) continue;
			if (fnmatch(pattern, de->d_name, FNM_CASEFOLD) != 0) continue;
			snprintf(path, sizeof(path), "%s%s", found_dir, de->d_name);
			if ((stat(path, &st) != 0) || !S_ISREG(st.st_mode)) continue;
			nf = realloc(found, sizeof(char *) * (size_t) (nfound + 1));
			if (nf == NULL) break;
			found = nf;
			found[nfound++] = strdup(de->d_name);
		}
		closedir(d);
		if (nfound > 1) qsort(found, (size_t) nfound, sizeof(char *), cmpstr);
	}

	if ((n < 0) || (n >= nfound) || (found[n] == NULL)) return 0;
	snprintf(path, sizeof(path), "%s%s", found_dir, found[n]);
	if (stat(path, &st) != 0) return 0;

	memset(xfbuf->x, 0, sizeof(xfbuf->x));
	xfbuf->fsize = (long) st.st_size;
	tt = localtime(&st.st_mtime);
	xfbuf->time = dos_time(tt);
	xfbuf->date = dos_date(tt);
	strncpy(xfbuf->name, found[n], sizeof(xfbuf->name) - 1);
	xfbuf->name[sizeof(xfbuf->name) - 1] = '\0';
	return 1;
}

/* As far as I can tell, this sets (if op = 1) or gets
 * if (op = 0) the timestamp on the file given by HANDLE,
 * where time is given as a 4-byte of 16-bit MS-DOS time
 * and 16-bit MS-DOS date.
 *
 * It is used in xmodem.c to preserve the creation date
 * of files received via TELINK.
 * */
#ifdef _WIN32
int _filetime(int op, HANDLE handle, uint16_t *timedat)
#else
int _filetime(int op, int handle, uint16_t *timedat)
#endif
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
#ifdef _WIN32
		{
		SYSTEMTIME systime;
		FILETIME win32time;
		systime.wYear = brokentime.tm_year + 1900;
		systime.wMonth = brokentime.tm_mon + 1;
		systime.wDay = brokentime.tm_mday;
		systime.wHour = brokentime.tm_hour;
		systime.wMinute = brokentime.tm_min;
		systime.wSecond = brokentime.tm_sec;
		systime.wMilliseconds = 0;
		SystemTimeToFileTime(&systime, &win32time);
		return SetFileTime(handle, &win32time, &win32time, &win32time);
		}
#else
		{
		struct timeval TVP[2];
		TVP[0].tv_sec = timestamp;
		TVP[0].tv_usec = 0;
		TVP[1].tv_sec = timestamp;
		TVP[1].tv_usec = 0;
		futimes(handle, TVP);
		}
#endif
		return 1;
	}
	return 0;
}
