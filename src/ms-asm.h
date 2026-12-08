#pragma once
#include <stdint.h>
#include "puppy.h"

uint16_t gtime(void);
uint16_t gdate(void);
/* 4 little-endian bytes to long integer */
long _ctol(const void *pos);
/* set file time of an open file */
int _filetime(int op, int f, uint16_t *timedat);
/* CRC-16 (XMODEM / CCITT) */
void clrcrc(void);
void updcrc(char c);
unsigned fincrc(void);
int chkcrc(void);
/* MSDOS find first / find next */
int _find(char *pathname, int n, struct _xfbuf *xfbuf);
