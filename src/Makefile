# Puppy BBS for Linux.
#
# Two versions of the BBS are built from the same source, selected with
# conditional compilation:
#
#   puppy-serial   -DPUP_SERIAL  dial-up BBS: Hayes modem on a serial port
#   puppy-net      -DPUP_NET     network BBS: ssh / telnet / inetd
#
# plus set-pup, which builds PUPPY.SYS and the data files from PUP.SET.
#
#   make            build everything
#   make serial     build just puppy-serial (and set-pup)
#   make net        build just puppy-net (and set-pup)

CC ?= gcc
CFLAGS ?= -O2 -g
WARN = -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter
CPPFLAGS += -D_DEFAULT_SOURCE
LDFLAGS ?=

BBS_SRCS = compat.c driver.c edit.c files.c login.c modemio.c \
	ms-asm.c ms-c.c msgbase.c pup.c pupmain.c quote.c sched.c \
	support.c xmodem.c

SERIAL_OBJS = $(BBS_SRCS:%.c=obj/serial/%.o) obj/serial/mdmfunc.o
NET_OBJS = $(BBS_SRCS:%.c=obj/net/%.o)
SETPUP_OBJS = obj/set-pup.o obj/compat.o

all: set-pup puppy-serial puppy-net

serial: set-pup puppy-serial

net: set-pup puppy-net

puppy-serial: $(SERIAL_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

puppy-net: $(NET_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

set-pup: $(SETPUP_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

obj/serial/%.o: %.c | obj/serial
	$(CC) $(CPPFLAGS) -DPUP_SERIAL $(CFLAGS) $(WARN) -MMD -MP -c $< -o $@

obj/net/%.o: %.c | obj/net
	$(CC) $(CPPFLAGS) -DPUP_NET $(CFLAGS) $(WARN) -MMD -MP -c $< -o $@

obj/%.o: %.c | obj
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -MMD -MP -c $< -o $@

obj obj/serial obj/net:
	mkdir -p $@

# Make a BBS directory with data files, ready to run: make bbs DIR=~/bbs
DIR ?= bbs
bbs: set-pup
	mkdir -p $(DIR)/files
	cp -n PUP.SET QUOTES.PUP *.HLP WELCOME.PUP $(DIR)/ 2>/dev/null || true
	cp -n files/* $(DIR)/files/ 2>/dev/null || true
	cd $(DIR) && $(CURDIR)/set-pup

clean:
	rm -rf obj

cleanall: clean
	rm -f set-pup puppy-serial puppy-net

.PHONY: all serial net clean cleanall bbs

-include $(wildcard obj/*.d obj/serial/*.d obj/net/*.d)
