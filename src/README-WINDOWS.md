# Puppy BBS on Windows

Windows gets the same two BBS programs as Linux, built from the same
source (`-DPUP_SERIAL` or `-DPUP_NET`, see `driver.h`). The Windows
driver is `driver-win32.c`.

| Program            | Callers come in by                                  |
|--------------------|-----------------------------------------------------|
| `puppy-serial.exe` | a Hayes modem on a COM port, like a phone BBS        |
| `puppy-net.exe`    | Puppy's own telnet server, or Windows OpenSSH        |

Pup is a one-line BBS: `PUPPY.SYS` is locked while a caller is on, and
a second caller gets a busy message.

> This port has been checked with a compiler against the Windows API
> declarations, but has not yet been run on a real Windows machine.
> Please report problems.

## Building

**Visual Studio 2015 or later**, from a Developer Command Prompt:

    nmake -f puppy.mak

This builds `set-pup.exe`, `puppy-serial.exe` and `puppy-net.exe`.
`puppybbs.sln` / `puppybbs.vcxproj` also work in the IDE; they build
the dial-up version (`PUP_SERIAL`). Change `PUP_SERIAL` to `PUP_NET` in
the project's preprocessor definitions for the network version.

**MinGW-w64 (MSYS2)**, or cross compiling from Linux:

    make
    make CC=x86_64-w64-mingw32-gcc      # cross compile

## Making a BBS directory

Make a directory, copy `PUP.SET`, `*.HLP`, `WELCOME.PUP`, `QUOTES.PUP`
and the `files` directory into it, and run `set-pup.exe` there. (With
MSYS2, `make bbs DIR=/c/bbs` does all that.) Edit `PUP.SET` and run
`set-pup.exe` again to change settings.

## The dial-up version

    cd C:\bbs
    C:\path\to\puppy-serial.exe -d COM3

* `-d port` picks the COM port. You can also put `serial-device COM3`
  in `PUP.SET`. Without either, Puppy uses COM<io-port + 1>, so the
  default `io-port 0` is COM1. Ports above COM9 work too.
* `-f` turns on RTS/CTS hardware flow control.
* `cd-bit`: 128 = DCD (the default), 32 = DSR, 16 = CTS, 0 = Carrier
  Detect isn't wired (Puppy then hangs up with DTR, `+++` and `ATH0`).
* The sysop console is the console window: `L` logs in locally, `I`
  re-initializes the modem, `?` is help, `Q` or `^C` quits.

## The network version

**Built-in telnet server.**

    puppy-net.exe -C C:\bbs -l 2323        (or -l 127.0.0.1:2323)

It listens on IPv4 and IPv6, writes the sysop log to the console, and
runs each caller on a thread (Windows has no `fork()`). Allow the port
in Windows Firewall. To run it as a service, use a service wrapper
such as NSSM.

**Windows OpenSSH.** Make a user for the BBS and force the command in
`C:\ProgramData\ssh\sshd_config`:

    Match User bbs
        ForceCommand C:\bbs\puppy-net.exe -C C:\bbs

Without `-l`, Puppy talks to the caller on its console: line input
and echo are turned off and VT input/output are turned on. If the
connection drops, Puppy notices, saves the caller record and exits.
It also works with pipes on stdin/stdout.

Other options: `-L file` writes the sysop log to a file, `-T` forces
telnet protocol, `-R` turns it off.

XMODEM (checksum and CRC) uploads and downloads work in both versions.

## Notes

* Filenames from callers are checked: Puppy refuses paths, drive
  letters, `..`, wildcards, device names (`CON`, `NUL`, `COM1` ... even
  with an extension), `PUPPY.*` and `FILES.PUP`.
* `Win32.Mak` is left over from the old `puppy.mak` and isn't used.
