/*
 *  linux/lib/write.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h> // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏

/**
 * write - 向文件写数据
 * @fd: 目标文件描述符
 * @buf: 数据来源缓冲区
 * @count: 要写入的字节数
 *
 * 该调用通过 _syscall3() 展开，直接触发 int 0x80，功能号为 __NR_write；
 * 向 fd 指定的文件写入 buf 中 count 个字节。
 *
 * Return: 成功返回实际写入的字节数；失败置 errno 并返回 -1。
 */
_syscall3(int,write,int,fd,const char *,buf,off_t,count)
