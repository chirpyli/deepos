/*
 *  linux/kernel/printk.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * When in kernel-mode, we cannot use printf, as fs is liable to
 * point to 'interesting' things. Make a printf with fs-saving, and
 * all is well.
 */
/*
 * 中文说明：内核态不能直接调用用户态printf，因为fs可能指向用户数据段。
 * printk 先用 vsprintf 格式化到内核缓冲区，再临时切换 fs，调用 tty_write 输出。
 */
#include <stdarg.h>
#include <stddef.h>

#include <linux/kernel.h>

static char buf[1024];	/* 格式化输出的临时缓冲区 */

extern int vsprintf(char * buf, const char * fmt, va_list args); /* 内核版格式化函数 */

/**
 * printk - 内核专用格式化打印函数
 * @fmt: 格式字符串
 *
 * 功能类似 printf，但只供内核使用。先用 vsprintf() 把可变参数格式化到内核缓冲区，
 * 再临时把 fs 指向内核数据段并调用 tty_write(0, ...) 输出，随后恢复 fs。
 *
 * Return: 实际写入字符串的字符数。
 */
int printk(const char *fmt, ...)
{
	va_list args;	/* 可变参数表 */
	int i;		/* 格式化后的字符串长度 */

	va_start(args, fmt);
	i=vsprintf(buf,fmt,args);
	va_end(args);
	/*
	 * 内联汇编：保存 fs 和 ds，令 fs=ds 以指向内核数据段，
	 * 以终端通道 0 调用 tty_write(0, buf, i)，随后恢复 fs 并把长度作为返回值。
	 */
	__asm__("push %%fs\n\t"
		"push %%ds\n\t"
		"pop %%fs\n\t"
		"pushl %0\n\t"
		"pushl $_buf\n\t"
		"pushl $0\n\t"
		"call _tty_write\n\t"
		"addl $8,%%esp\n\t"
		"popl %0\n\t"
		"pop %%fs"
		::"r" (i):"ax","cx","dx");
	return i;
}
