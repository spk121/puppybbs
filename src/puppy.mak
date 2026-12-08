# Puppy BBS for Windows, Microsoft C (Visual Studio 2015 or later).
#
# From a "Developer Command Prompt" (or "x64 Native Tools Command Prompt"):
#
#   nmake -f puppy.mak            build everything
#   nmake -f puppy.mak clean      remove the object files
#   nmake -f puppy.mak cleanall   ... and the programs
#
# Two versions of the BBS are built from the same source, selected with
# conditional compilation:
#
#   puppy-serial.exe  /DPUP_SERIAL  dial-up BBS: Hayes modem on a COM port
#   puppy-net.exe     /DPUP_NET     network BBS: telnet server, or a caller
#                                   on the console (Windows OpenSSH)
#
# plus set-pup.exe, which builds PUPPY.SYS and the data files from PUP.SET.
#
# With MinGW-w64 gcc (MSYS2) use the GNU Makefile instead: "make".

CC = cl
CFLAGS = /nologo /W3 /O2 /Zi /MT /TC /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_DEPRECATE
LINK = link
LFLAGS = /nologo /DEBUG /SUBSYSTEM:CONSOLE
LIBS = ws2_32.lib kernel32.lib

SERIAL_OBJS = obj\serial\compat.obj obj\serial\driver.obj \
	obj\serial\driver-win32.obj obj\serial\edit.obj obj\serial\files.obj \
	obj\serial\login.obj obj\serial\modemio.obj obj\serial\ms-asm.obj \
	obj\serial\ms-c.obj obj\serial\msgbase.obj obj\serial\pup.obj \
	obj\serial\pupmain.obj obj\serial\quote.obj obj\serial\sched.obj \
	obj\serial\support.obj obj\serial\telnet.obj obj\serial\xmodem.obj \
	obj\serial\mdmfunc.obj

NET_OBJS = obj\net\compat.obj obj\net\driver.obj \
	obj\net\driver-win32.obj obj\net\edit.obj obj\net\files.obj \
	obj\net\login.obj obj\net\modemio.obj obj\net\ms-asm.obj \
	obj\net\ms-c.obj obj\net\msgbase.obj obj\net\pup.obj \
	obj\net\pupmain.obj obj\net\quote.obj obj\net\sched.obj \
	obj\net\support.obj obj\net\telnet.obj obj\net\xmodem.obj

SETPUP_OBJS = obj\set-pup.obj obj\compat.obj

all: set-pup.exe puppy-serial.exe puppy-net.exe

puppy-serial.exe: obj\serial $(SERIAL_OBJS)
	$(LINK) $(LFLAGS) /OUT:$@ $(SERIAL_OBJS) $(LIBS)

puppy-net.exe: obj\net $(NET_OBJS)
	$(LINK) $(LFLAGS) /OUT:$@ $(NET_OBJS) $(LIBS)

set-pup.exe: obj $(SETPUP_OBJS)
	$(LINK) $(LFLAGS) /OUT:$@ $(SETPUP_OBJS) $(LIBS)

{.}.c{obj\serial}.obj:
	$(CC) $(CFLAGS) /DPUP_SERIAL /c /Fo$@ /Fdobj\serial\ $<

{.}.c{obj\net}.obj:
	$(CC) $(CFLAGS) /DPUP_NET /c /Fo$@ /Fdobj\net\ $<

{.}.c{obj}.obj:
	$(CC) $(CFLAGS) /c /Fo$@ /Fdobj\ $<

obj:
	-mkdir obj

obj\serial: obj
	-mkdir obj\serial

obj\net: obj
	-mkdir obj\net

clean:
	-rmdir /s /q obj

cleanall: clean
	-del /q set-pup.exe puppy-serial.exe puppy-net.exe *.pdb *.ilk
