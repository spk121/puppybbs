#pragma once
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif
#include <stdint.h>
#include "puppy.h"

uint16_t gtime(void);
uint16_t gdate(void);
/* 4 little-endian bytes to long integer */
long _ctol(const void *pos);
/* set file time */
#ifdef _WIN32
int _filetime(int op, HANDLE handle, uint16_t *timedat);
#else
int _filetime(int op, int handle, uint16_t *timedat);
#endif
/* CRC-16 (XMODEM / CCITT) */
void clrcrc(void);
void updcrc(char c);
unsigned fincrc(void);
int chkcrc(void);
/* MSDOS find first / find next */
int _find(char *pathname, int n, struct _xfbuf *xfbuf);
