/*
 *  linux/lib/_exit.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h>

/**
 * _exit - 通过 sys_exit 直接终止当前进程
 * @exit_code: 传给 sys_exit 的退出码
 *
 * _exit() 是 exit 系统调用的用户态直接入口，不使用 unistd.h 中的 _syscall1() 模板。
 * sys_exit() 调用 do_exit() 释放资源、通知父进程并调用 schedule()；当前任务进入
 * TASK_ZOMBIE 后不再返回。返回类型写成 volatile void，既不读取返回值也不设置 errno。
 */
volatile void _exit(int exit_code)
{
	// int 是 x86 汇编里的软中断指令（interrupt instruction）
	// $0x80：AT&T 汇编语法中的立即数，表示中断向量号 0x80，即十进制 128。
	// 在 Linux 0.11 中，0x80号中断被设置成系统调用入口 _system_call
	// 执行 int $0x80 后，CPU 从用户态陷入内核态，跳转到内核的 _system_call
	__asm__("int $0x80"::"a" (__NR_exit),"b" (exit_code));
}