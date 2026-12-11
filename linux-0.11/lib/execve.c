/*
 *  linux/lib/execve.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h> // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏

/**
 * execve - 加载并执行指定程序
 * @file: 被执行程序的文件名
 * @argv: 命令行参数指针数组
 * @envp: 环境变量指针数组
 *
 * 该调用通过 _syscall3() 展开，直接触发 int 0x80，功能号为 __NR_execve。
 * 参见 include/unistd.h 和 fs/exec.c。调用成功后当前进程映像被新程序替换，不再返回。
 *
 * Return: 失败时置 errno 并返回 -1；成功时不返回。
 */
_syscall3(int,execve,const char *,file,char **,argv,char **,envp)
