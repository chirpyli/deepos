# Modern toolchain configuration for Linux 0.11 debug build.
# Keep toolchain flags here so every Makefile uses one consistent setup.

AR	= ar
AS	= as --32
LD	= ld
LDFLAGS	= -m elf_i386 -Ttext 0x0 -e startup_32
CC	= gcc
CPP	= cpp -nostdinc

CFLAGS	= -g -O -m32 -std=gnu89 -fcommon \
		  -fno-pie -fno-stack-protector -fno-builtin \
		  -fleading-underscore \
		  -fno-asynchronous-unwind-tables \
		  -fomit-frame-pointer -fstrength-reduce
