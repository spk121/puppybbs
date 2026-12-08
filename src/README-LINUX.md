# Puppy BBS on Linux

The same source builds two BBS programs, picked with conditional
compilation (`-DPUP_SERIAL` or `-DPUP_NET`, see `driver.h`):

| Program        | Callers come in by                               |
|----------------|--------------------------------------------------|
| `puppy-serial` | a Hayes modem on a serial port, like a phone BBS |
| `puppy-net`    | ssh, telnet, inetd/xinetd/systemd, or Puppy's own telnet listener |

Both versions share the data files, and both lock `PUPPY.SYS` while a
caller is on. Pup is a one-line BBS: if someone else is already on, a
new caller gets a busy message.

## Building

    make            # set-pup, puppy-serial and puppy-net
    make serial     # just set-pup and puppy-serial
    make net        # just set-pup and puppy-net

## Making a BBS directory

    make bbs DIR=$HOME/bbs

This copies `PUP.SET`, the help, welcome and quote files and `files/`
into `$HOME/bbs`, then runs `set-pup` there to make `PUPPY.SYS`, the
message base and the caller file. Edit `PUP.SET` and run `set-pup`
again to change settings. Run Puppy from that directory (or use
`puppy-net -C dir`).

## The dial-up version

    cd ~/bbs && /path/to/puppy-serial -d /dev/ttyUSB0

* `-d device` picks the serial port. You can also put
  `serial-device /dev/ttyUSB0` in `PUP.SET`. Without either one, Puppy
  uses `/dev/ttyS<io-port>`.
* `-f` turns on RTS/CTS hardware flow control.
* `max-baud` is the speed Puppy uses to talk to the modem. After a
  connection Puppy sets the port to the speed of the connection, as
  1980s modems expected. Turn off DTE speed locking on a modern modem.
* `cd-bit` is the bit in the old IBM PC modem status register: 128 = DCD
  (the default), 32 = DSR, 16 = CTS. Use `cd-bit 0` if Carrier Detect
  isn't wired (a null modem cable, say). Puppy then can't see the caller
  hang up, so it drops DTR and sends `+++` and `ATH0` to end a call.
* The modem has to send numeric result codes (`V0`), as the default
  `modem-string` sets up.
* At the console: `L` logs in locally, `I` re-initializes the modem,
  `?` is help, and `^C` or `Q` quits.

## The network version

**ssh.** Make a user for the BBS and force the command in `sshd_config`:

    Match User bbs
        ForceCommand /path/to/puppy-net -C /home/bbs/bbs
        PermitTTY yes

Puppy puts the terminal in raw mode and does its own echoing. If the
client hangs up, Puppy notices, saves the caller record and exits.

**inetd / xinetd / systemd.** Run `puppy-net -C /path/to/bbs` with the
socket on stdin/stdout. A socket gets telnet protocol automatically:
WILL ECHO, SGA and BINARY are negotiated, IAC bytes are escaped, and
CR LF / CR NUL become CR. For example, in `/etc/inetd.conf`:

    telnet stream tcp nowait bbs /path/to/puppy-net puppy-net -C /home/bbs/bbs

**Built-in listener.**

    puppy-net -C ~/bbs -l 2323        # or -l 127.0.0.1:2323

This forks one process per call and writes the sysop log to stdout.

Other options: `-L file` writes the sysop log to a file (in stdin/stdout
mode there is no log by default), `-T` forces telnet protocol and `-R`
turns it off.

XMODEM (checksum and CRC) uploads and downloads work over both
versions. On telnet the transfer is 8-bit clean with IAC escaping.

## Notes

* Filenames sent by callers are checked: Puppy refuses paths, `..`,
  device names, `PUPPY.*` and `FILES.PUP`. Files are matched without
  regard to upper/lower case, the way MSDOS matched them.
* For Windows, see `README-WINDOWS.md`. The Linux driver is `driver.c`;
  the Windows one is `driver-win32.c`. The telnet code (`telnet.c`) and
  everything above the driver are shared.
