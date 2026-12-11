#
# Linux 0.11 内存管理子目录的 Makefile。
# memory.c 负责页表、缺页和写时复制；page.s 负责页异常的汇编入口。
#

CC	=gcc
CFLAGS	=-O -Wall -fstrength-reduce -fcombine-regs -fomit-frame-pointer \
	-finline-functions -nostdinc -I../include
AS	=gas
AR	=gar
LD	=gld
CPP	=gcc -E -nostdinc -I../include

.c.o:
	$(CC) $(CFLAGS) \
	-c -o $*.o $<
.s.o:
	$(AS) -o $*.o $<
.c.s:
	$(CC) $(CFLAGS) \
	-S -o $*.s $<

# memory.o：内存管理和页表操作；page.o：页异常入口
OBJS	= memory.o page.o

all: mm.o

# 把两个目标文件合并成可被顶层 Makefile 链接的 mm.o
mm.o: $(OBJS)
	$(LD) -r -o mm.o $(OBJS)

clean:
	rm -f core *.o *.a tmp_make
	for i in *.c;do rm -f `basename $$i .c`.s;done

# 重新生成 memory.o 的头文件依赖关系
dep:
	sed '/\#\#\# Dependencies/q' < Makefile > tmp_make
	(for i in *.c;do $(CPP) -M $$i;done) >> tmp_make
	cp tmp_make Makefile

### Dependencies:
memory.o : memory.c ../include/signal.h ../include/sys/types.h \
  ../include/asm/system.h ../include/linux/sched.h ../include/linux/head.h \
  ../include/linux/fs.h ../include/linux/mm.h ../include/linux/kernel.h 
