/*
 *  linux/lib/setsid.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h> // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏

/**
 * setsid - 创建新会话并设置进程组号
 *
 * 该调用通过 _syscall0() 展开。若调用进程不是进程组组长，则创建新会话：
 * 调用进程成为会话组长和新进程组组长，且没有控制终端；其组 id 和会话 id 都设为 pid，
 * 并成为新会话和新进程组中的唯一进程。
 *
 * Return: 成功返回调用进程的会话 id；失败置 errno 并返回 -1。
 */
_syscall0(pid_t,setsid)
