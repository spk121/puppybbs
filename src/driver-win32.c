/*
	Puppy hardware driver for Windows (Win32).

	Built with -DPUP_SERIAL this drives a modem on a COM port.
	Built with -DPUP_NET it talks to a caller on a Winsock socket (from
	the built-in telnet listener) or on stdin/stdout (a console, such as
	the one Windows OpenSSH gives a ForceCommand, or pipes).

	See driver.h for the interface. driver.c is the Linux version.
*/
#ifdef _WIN32		/* the whole file */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>		/* (these must come before puppy.h) */
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ascii.h"
#include "compat.h"
#include "driver.h"
#include "ms-c.h"
#include "puppy.h"
#include "pupmem.h"
#include "telnet.h"

/* Standard Fido driver parameters. */

/* CRT variables */
unsigned cols = 80;		/* number of CRT columns */
unsigned lines = 24;		/* number of CRT lines, total */
unsigned top = 0;		/* first line NUMBER */
unsigned bottom = 23;		/* bottom line NUMBER */

char ulcorner = '+';		/* graphic characters for boxes */
char urcorner = '+';
char llcorner = '+';
char lrcorner = '+';
char vertbar = '|';
char horizbar = '-';

char graph_on[80] = "";		/* enable graphics */
char graph_off[80] = "";	/* disable graphics */

/* Modem variables */

uint16_t cd_bit = 0x80;		/* bit to test for Carrier Detect, */
uint16_t iodev = 0;		/* serial channel number */

void scrinit(void)
{
	cols = 80;
	lines = 24;
	top = 0;
	bottom = 23;

	ulcorner = '+';
	urcorner = '+';
	llcorner = '+';
	lrcorner = '+';
	vertbar = '|';
	horizbar = '-';
}

/* ------------------------------------------------------------------ */
/* Clock                                                               */
/* ------------------------------------------------------------------ */

static long session_start;	/* clk_ms() at clr_clk() */
static ULONGLONG clk_base;	/* GetTickCount64() at program start */

/* A Windows long is only 32 bits, so this wraps after 24.8 days of
running. The callers only ever subtract two clk_ms() values, which still
comes out right across the wrap (two's complement), so it's harmless. */

long clk_ms(void)
{
	if (clk_base == 0) clk_base = GetTickCount64() - 1;
	return (long) (int32_t) (uint32_t) (GetTickCount64() - clk_base);
}

int clk_minutes(void)
{
	return (int) ((clk_ms() - session_start) / 60000L);
}

void clr_clk(void)
{
	session_start = clk_ms();
}

void set_clk(void)
{
	clr_clk();
}

void reset_clk(void)
{
}

#ifdef PUP_SERIAL
/* ================================================================== */
/*                                                                    */
/*  COM PORT / MODEM DRIVER                                           */
/*                                                                    */
/* ================================================================== */

char serial_device[SS] = "";	/* from the command line, if any */
int serial_rtscts = 0;		/* 1 == hardware flow control */

static HANDLE port = INVALID_HANDLE_VALUE;	/* the open COM port */
static int next_char = -1;	/* one character lookahead */

static void winerr(const char *what, const char *dev)
{
	char msg[256];

	msg[0] = '\0';
	FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL, GetLastError(), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
		msg, sizeof(msg), NULL);
	msg[strcspn(msg, "\r\n")] = '\0';
	lprintf("Pup says: \"%s %s: %s\"\r\n", what, dev, msg);
}

/* Full hardware initialization. Opens the COM port, sets it to 8N1 at
the max. baud rate, raises DTR. */

void init(void)
{
	char dev[SS], path[SS + 8];
	COMMTIMEOUTS to;
	DCB dcb;

	scrinit();

	if (*serial_device) strcpy(dev, serial_device);
	else if (*pup.device) strcpy(dev, pup.device);
	else sprintf(dev, "COM%u", (unsigned) iodev + 1);	/* io-port 0 = COM1 */

	/* "\\.\COM10" style names work for all ports, even above COM9 */
	if (strncmp(dev, "\\\\", 2) == 0) strcpy(path, dev);
	else sprintf(path, "\\\\.\\%s", dev);

	port = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		OPEN_EXISTING, 0, NULL);
	if (port == INVALID_HANDLE_VALUE) {
		winerr("Can't open serial port", dev);
		lprintf("          (Use \"L\" to login locally.)\r\n");
		return;
	}
	SetupComm(port, 4096, 4096);

	/* Reads return at once with whatever is there; writes give up
	after 30 seconds (stuck flow control). */
	memset(&to, 0, sizeof(to));
	to.ReadIntervalTimeout = MAXDWORD;
	to.WriteTotalTimeoutConstant = 30000;
	SetCommTimeouts(port, &to);

	memset(&dcb, 0, sizeof(dcb));
	dcb.DCBlength = sizeof(dcb);
	if (!GetCommState(port, &dcb)) {
		winerr("Not a serial port:", dev);
		CloseHandle(port);
		port = INVALID_HANDLE_VALUE;
		return;
	}
	dcb.fBinary = TRUE;
	dcb.fParity = FALSE;
	dcb.ByteSize = 8;
	dcb.Parity = NOPARITY;
	dcb.StopBits = ONESTOPBIT;
	dcb.fOutxCtsFlow = serial_rtscts ? TRUE : FALSE;
	dcb.fRtsControl = serial_rtscts ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
	dcb.fOutxDsrFlow = FALSE;
	dcb.fDsrSensitivity = FALSE;
	dcb.fDtrControl = DTR_CONTROL_ENABLE;
	dcb.fOutX = FALSE;
	dcb.fInX = FALSE;
	dcb.fErrorChar = FALSE;
	dcb.fNull = FALSE;
	dcb.fAbortOnError = FALSE;
	SetCommState(port, &dcb);
	PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR);
	lprintf("Pup says: \"Using serial port %s\"\r\n", dev);

	baud(pup.maxbaud);
	raise_dtr();
}

void uninit(void)
{
	reset_clk();
	if (port != INVALID_HANDLE_VALUE) {
		lower_dtr();
		CloseHandle(port);
		port = INVALID_HANDLE_VALUE;
	}
}

void baud(int datarate)
{
	DCB dcb;

	if (port == INVALID_HANDLE_VALUE) return;
	memset(&dcb, 0, sizeof(dcb));
	dcb.DCBlength = sizeof(dcb);
	if (!GetCommState(port, &dcb)) return;
	dcb.BaudRate = (DWORD) datarate;
	if (!SetCommState(port, &dcb))
		lprintf("Pup says: \"Can't set %d baud\"\r\n", datarate);
}

/* Return TRUE if a character is available to be read from the modem. */

int _mconstat(void)
{
	unsigned char c;
	DWORD n = 0;

	if (next_char != -1) return 1;
	if (port == INVALID_HANDLE_VALUE) return 0;
	if (ReadFile(port, &c, 1, &n, NULL) && (n == 1)) {
		next_char = c;
		return 1;
	}
	return 0;
}

/* Return the next available character from the modem. */

unsigned char _mconin(void)
{
	int c;

	if (!_mconstat()) return 0;
	c = next_char;
	next_char = -1;
	return (unsigned char) c;
}

/* Write a character to the modem. */

void _mconout(char c)
{
	DWORD n = 0;

	if (port == INVALID_HANDLE_VALUE) return;
	if (!WriteFile(port, &c, 1, &n, NULL) || (n != 1))
		lprintf("Pup says: \"Can't write to the serial port\"\r\n");
}

/* Translate the PUP.SET cd-bit (a bit in the IBM PC async card's Modem
Status Register) into the Win32 modem status. 0 means "ignore carrier". */

static DWORD cd_mask(void)
{
	DWORD m = 0;

	if (cd_bit & 0x80) m |= MS_RLSD_ON;	/* DCD */
	if (cd_bit & 0x40) m |= MS_RING_ON;	/* RI */
	if (cd_bit & 0x20) m |= MS_DSR_ON;	/* DSR */
	if (cd_bit & 0x10) m |= MS_CTS_ON;	/* CTS */
	return m;
}

/* Return true if modem is connected. */

int _cd(void)
{
	DWORD status = 0, mask;

	if (port == INVALID_HANDLE_VALUE) return 0;
	mask = cd_mask();
	if (mask == 0) return 1;		/* no carrier detect wired */
	if (!GetCommModemStatus(port, &status)) return 0;
	return (status & mask) != 0;
}

void lower_dtr(void)
{
	if (port != INVALID_HANDLE_VALUE) EscapeCommFunction(port, CLRDTR);
}

void raise_dtr(void)
{
	if (port != INVALID_HANDLE_VALUE) EscapeCommFunction(port, SETDTR);
}

/* Return true if characters are still waiting to go out. */

int _mbusy(void)
{
	COMSTAT st;
	DWORD errors;

	if (port == INVALID_HANDLE_VALUE) return 0;
	if (!ClearCommError(port, &errors, &st)) return 0;
	return st.cbOutQue > 0;
}

/* Wait up to ms milliseconds for a character from the modem. */

int _mwait(long ms)
{
	long start = clk_ms();

	while (!_mconstat()) {
		if (clk_ms() - start >= ms) return 0;
		Sleep(10);
	}
	return 1;
}

void _mrawmode(int on)
{
	(void) on;
}

int _mopen(void)
{
	return port != INVALID_HANDLE_VALUE;
}

/* Wait for something from the modem or the local keyboard. */

void idle_wait(long ms)
{
	long start = clk_ms();

	while (!_mconstat() && !kbd_wait(0)) {
		if (clk_ms() - start >= ms) return;
		Sleep(10);
	}
}

#endif /* PUP_SERIAL */

#ifdef PUP_NET
/* ================================================================== */
/*                                                                    */
/*  NETWORK DRIVER: TELNET (WINSOCK), CONSOLE, PIPES                  */
/*                                                                    */
/* ================================================================== */

/* Windows has no poll() that works on consoles, pipes and sockets alike,
so a reader thread does blocking reads and puts the bytes in a buffer;
the BBS takes them out from there. */

static SOCKET sock = INVALID_SOCKET;	/* caller's socket, or */
static HANDLE hin = INVALID_HANDLE_VALUE;	/* stdin and */
static HANDLE hout = INVALID_HANDLE_VALUE;	/* stdout */
static int console_in, console_out;	/* 1 == hin/hout is a console */
static DWORD in_mode, out_mode;		/* console modes to restore */

static volatile LONG lost = 1;		/* 1 == "carrier" lost */
static volatile LONG reader_eof;	/* reader thread saw EOF/error */
static HANDLE reader = NULL;		/* the reader thread */
static HANDLE data_ev = NULL;		/* set when raw data is waiting */
static CRITICAL_SECTION cs;		/* guards the raw buffer */
static int cs_ok;

/* A caller who stops reading mustn't hang us (and keep the line busy)
forever. Sockets get a send timeout. Console and pipe writes have none,
so a watchdog thread cancels a WriteFile() that takes over 30 seconds. */

#define WRITE_TIMEOUT 30000

static HANDLE writer = NULL;		/* thread doing the writes */
static HANDLE watchdog = NULL;		/* the watchdog thread */
static HANDLE watchdog_stop = NULL;	/* tells it to quit */
static volatile LONG write_busy;	/* 1 == a WriteFile() is going */
static volatile LONG write_start;	/* GetTickCount() when it started */

static unsigned char rbuf[4096];	/* raw bytes from the reader */
static unsigned rhead, rtail;

static unsigned rroom(void)
{
	return (unsigned) ((rtail + sizeof(rbuf) - rhead - 1) % sizeof(rbuf));
}

static unsigned __stdcall reader_main(void *arg)
{
	const SOCKET s = sock;		/* (net_end() changes these) */
	const HANDLE h = hin;
	const int con = console_in;
	unsigned char buf[512];
	unsigned i;
	int n;

	(void) arg;
	while (!lost) {
		if (s != INVALID_SOCKET) {
			n = recv(s, (char *) buf, sizeof(buf), 0);
		} else {
			DWORD got = 0;
			if (!ReadFile(h, buf, sizeof(buf), &got, NULL)) n = -1;
			else n = (int) got;
			if ((n == 0) && con) continue;		/* not EOF */
		}
		if (n <= 0) break;			/* EOF or error */

		i = 0;
		while ((i < (unsigned) n) && !lost) {
			EnterCriticalSection(&cs);
			while ((i < (unsigned) n) && (rroom() > 0)) {
				rbuf[rhead] = buf[i++];
				rhead = (rhead + 1) % sizeof(rbuf);
			}
			SetEvent(data_ev);
			LeaveCriticalSection(&cs);
			if (i < (unsigned) n) Sleep(10);	/* buffer full */
		}
	}
	InterlockedExchange(&reader_eof, 1);
	SetEvent(data_ev);
	return 0;
}

static unsigned __stdcall watchdog_main(void *arg)
{
	(void) arg;
	while (WaitForSingleObject(watchdog_stop, 1000) != WAIT_OBJECT_0) {
		if (write_busy &&
		    ((DWORD) (GetTickCount() - (DWORD) write_start) > WRITE_TIMEOUT))
			CancelSynchronousIo(writer);	/* WriteFile() fails */
	}
	return 0;
}

/* Send bytes to the caller (telnet replies, output). */

static void send_raw(const unsigned char *buf, size_t n)
{
	while (!lost && (n > 0)) {
		int w;
		if (sock != INVALID_SOCKET) {
			w = send(sock, (const char *) buf, (int) n, 0);
		} else {
			DWORD put = 0;
			InterlockedExchange(&write_start, (LONG) GetTickCount());
			InterlockedExchange(&write_busy, 1);
			w = WriteFile(hout, buf, (DWORD) n, &put, NULL) ? (int) put : -1;
			InterlockedExchange(&write_busy, 0);
		}
		if (w <= 0) {
			InterlockedExchange(&lost, 1);
			return;
		}
		buf += w;
		n -= (size_t) w;
	}
}

/* Move raw bytes from the reader into the telnet code. */

static void fill(void)
{
	unsigned char buf[512];
	unsigned n = 0, room;

	if (lost) return;
	room = tn_room();
	if (room > sizeof(buf)) room = sizeof(buf);

	EnterCriticalSection(&cs);
	while ((rtail != rhead) && (n < room)) {
		buf[n++] = rbuf[rtail];
		rtail = (rtail + 1) % sizeof(rbuf);
	}
	if (rtail == rhead) {
		/* Only hang up at EOF once everything before it has been
		handed over; the next call (with nothing left) does that. */
		if (!reader_eof) ResetEvent(data_ev);
		else if (n == 0) InterlockedExchange(&lost, 1);
	}
	LeaveCriticalSection(&cs);

	for (room = 0; room < n; room++) tn_input(buf[room]);
}

/* The console window was closed, or the ssh connection dropped. */

static BOOL WINAPI on_console_event(DWORD type)
{
	if ((type == CTRL_CLOSE_EVENT) || (type == CTRL_LOGOFF_EVENT) ||
	    (type == CTRL_SHUTDOWN_EVENT)) {
		InterlockedExchange(&lost, 1);
		if (data_ev) SetEvent(data_ev);
		Sleep(3000);	/* give the BBS time to save and exit */
	}
	return TRUE;		/* (Control-C, Control-Break: ignore) */
}

static void start(int telnet)
{
	if (!cs_ok) {
		InitializeCriticalSection(&cs);
		cs_ok = 1;
	}
	if (data_ev == NULL) data_ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	ResetEvent(data_ev);
	rhead = rtail = 0;
	InterlockedExchange(&reader_eof, 0);
	InterlockedExchange(&lost, 0);
	tn_reset(telnet, send_raw);

	reader = (HANDLE) _beginthreadex(NULL, 0, reader_main, NULL, 0, NULL);
	if (reader == NULL) InterlockedExchange(&lost, 1);
	tn_start();
	datarate = linkrate = 57600;	/* for download time estimates */
}

/* Attach a caller on a socket. */

void net_session_sock(uintptr_t s, int telnet)
{
	BOOL on = TRUE;
	DWORD timeout = WRITE_TIMEOUT;

	sock = (SOCKET) s;
	hin = hout = INVALID_HANDLE_VALUE;
	console_in = console_out = 0;
	setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (const char *) &on, sizeof(on));
	setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *) &timeout, sizeof(timeout));
	start(telnet);
}

/* Attach a caller on stdin/stdout. A console is put in "raw" mode: Pup
does its own echoing and line editing. */

void net_session_stdio(int telnet)
{
	sock = INVALID_SOCKET;
	hin = GetStdHandle(STD_INPUT_HANDLE);
	hout = GetStdHandle(STD_OUTPUT_HANDLE);

	console_in = GetConsoleMode(hin, &in_mode) ? 1 : 0;
	if (console_in) {
		/* VT input: keys arrive as plain bytes, Enter as CR */
		if (!SetConsoleMode(hin, ENABLE_VIRTUAL_TERMINAL_INPUT))
			SetConsoleMode(hin, 0);
	}
	console_out = GetConsoleMode(hout, &out_mode) ? 1 : 0;
	if (console_out) {
		if (!SetConsoleMode(hout, ENABLE_PROCESSED_OUTPUT |
		    ENABLE_VIRTUAL_TERMINAL_PROCESSING))
			SetConsoleMode(hout, ENABLE_PROCESSED_OUTPUT);
	}
	SetConsoleCtrlHandler(on_console_event, TRUE);

	/* this thread does the writes; the watchdog keeps an eye on them */
	write_busy = 0;
	if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(),
	    GetCurrentProcess(), &writer, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
		watchdog_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
		if (watchdog_stop)
			watchdog = (HANDLE) _beginthreadex(NULL, 0, watchdog_main, NULL, 0, NULL);
	}
	start(telnet);
}

void init(void)
{
	scrinit();
}

void uninit(void)
{
	discon();
}

/* Hang up on the caller. */

void discon(void)
{
	InterlockedExchange(&lost, 1);
	limit = 0;
	if (sock != INVALID_SOCKET) {
		shutdown(sock, SD_BOTH);	/* wakes up the reader */
	} else {
		if (console_in) {
			SetConsoleMode(hin, in_mode);
			console_in = 0;
		}
		if (console_out) {
			SetConsoleMode(hout, out_mode);
			console_out = 0;
		}
	}
	if (data_ev) SetEvent(data_ev);
}

/* Done with this caller: hang up, and clean up the reader thread. */

void net_end(void)
{
	discon();
	if (reader != NULL) {
		if (WaitForSingleObject(reader, 1000) != WAIT_OBJECT_0) {
			/* still stuck in recv() or ReadFile() */
			if (sock != INVALID_SOCKET) {
				closesocket(sock);	/* that wakes up recv() */
				sock = INVALID_SOCKET;
			} else {
				CancelSynchronousIo(reader);
			}
			WaitForSingleObject(reader, 2000);
		}
		CloseHandle(reader);
		reader = NULL;
	}
	if (watchdog != NULL) {
		SetEvent(watchdog_stop);
		WaitForSingleObject(watchdog, 3000);
		CloseHandle(watchdog);
		watchdog = NULL;
	}
	if (watchdog_stop != NULL) {
		CloseHandle(watchdog_stop);
		watchdog_stop = NULL;
	}
	if (writer != NULL) {
		CloseHandle(writer);
		writer = NULL;
	}
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
}

void baud(int datarate)
{
	(void) datarate;
}

int _mconstat(void)
{
	if (!tn_avail()) fill();
	return tn_avail();
}

unsigned char _mconin(void)
{
	if (!_mconstat()) return 0;
	return tn_get();
}

void _mconout(char c)
{
	unsigned char b[2];

	if (lost) return;
	send_raw(b, tn_escape((unsigned char) c, b));
}

int _cd(void)
{
	if (!lost && !tn_avail()) fill();	/* notice EOF */
	return !lost;
}

void lower_dtr(void)
{
	discon();
}

void raise_dtr(void)
{
}

int _mbusy(void)
{
	return 0;
}

int _mwait(long ms)
{
	if (_mconstat()) return 1;
	if (lost || (data_ev == NULL)) {
		Sleep((DWORD) (ms > 0 ? ms : 0));
		return 0;
	}
	WaitForSingleObject(data_ev, (DWORD) (ms > 0 ? ms : 0));
	return _mconstat();
}

/* During XMODEM transfers every byte counts: no CR/LF fiddling. */

void _mrawmode(int on)
{
	tn_rawmode(on);
}

void idle_wait(long ms)
{
	_mwait(ms);
}

int _mopen(void)
{
	return !lost;
}

#endif /* PUP_NET */

#else
typedef int pup_see_driver_c; /* (ISO C wants something here) */
#endif /* _WIN32 */
