/*
 *  linux/lib/close.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h> // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；如定义了 __LIBRARY__，则还含系统调用号和内嵌汇编 _syscall 宏

/**
 * close - 关闭文件描述符
 * @fd: 要关闭的文件描述符
 *
 * 该调用通过 _syscall1() 展开，直接触发 int 0x80，功能号为 __NR_close。
 *
 * Return: 成功返回 0；失败置 errno 并返回 -1。
 */
_syscall1(int,close,int,fd)
