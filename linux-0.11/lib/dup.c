/*
 *  linux/lib/dup.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h> // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏

/**
 * dup - 复制文件描述符
 * @fd: 待复制的文件描述符
 *
 * 该调用通过 _syscall1() 展开，直接触发 int 0x80，功能号为 __NR_dup。
 * 新旧描述符共享文件锁、读写指针和文件标志；例如 lseek() 改变一个描述符的
 * 读写位置后另一个也随之改变，但不共享 close-on-exec 标志。
 * 新描述符使用数值最小的未使用描述符。
 *
 * Return: 成功返回新的文件描述符；失败置 errno 并返回 -1。
 */
_syscall1(int,dup,int,fd)
