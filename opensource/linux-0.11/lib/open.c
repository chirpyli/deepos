/*
 *  linux/lib/open.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h>  // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏
#include <stdarg.h>  // 标准参数头文件，以宏的形式定义变量参数列表：类型 va_list 和三个宏 va_start、va_arg、va_end

/**
 * open - 打开并有可能创建一个文件
 * @filename: 文件名
 * @flag: 文件打开标志，O_RDONLY/O_WRONLY/O_RDWR 之一，可与其他标志组合（参见 fs/open.c）
 *
 * open() 把文件名转换成文件描述符。成功时返回进程尚未打开的最小数值描述符，
 * 该描述符不与其他进程共享；执行 exec 时保持打开，读写指针置于文件开始位置。
 * 可变参数 ... 在创建文件时表示文件属性 mode。
 *
 * Return: 成功返回文件描述符；失败置 errno 并返回 -1。
 */
int open(const char * filename, int flag, ...)
{
	register int res; // 寄存器变量 res，用于保存 eax 返回的描述符或出错码，便于高效访问
	va_list arg;      // 可变参数列表

	// 利用 va_start 取得 flag 后面参数的指针，然后调用系统中断 int 0x80，功能 open。
	// "=a"(res)  - eax 返回描述符或出错码；
	// "0"(__NR_open) - eax 系统调用号 __NR_open；
	// "b"(filename)  - ebx 文件名；"c"(flag) - ecx 打开标志；
	// "d"(va_arg(arg,int)) - edx 后随参数（文件属性 mode）。
	va_start(arg,flag);
	__asm__("int $0x80"
		:"=a" (res)
		:"0" (__NR_open),"b" (filename),"c" (flag),
		"d" (va_arg(arg,int)));
	// 返回值大于或等于 0 表示是一个文件描述符，直接返回之。
	if (res>=0)
		return res;
	// 否则返回值小于 0，代表一个出错码：设置出错码并返回 -1。
	errno = -res;
	return -1;
}
