/*
 *  linux/fs/fcntl.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件控制：
 * 本文件实现了文件控制系统调用 fcntl() 以及两个文件句柄（描述符）复制
 * 系统调用 dup() 和 dup2()。dup2() 中指定了新句柄的最小数值，而 dup()
 * 则返回当前值最小的未用句柄。fcntl() 用于修改已打开文件的状态或复制
 * 句柄操作。
 *
 * dup() 和 dup2() 返回的新文件句柄与被复制的原句柄将共用同一个文件表项，
 * 即它们共享同一个文件读写指针。dup() 或 dup2() 复制的句柄在进程执行
 * exec() 类函数时不会被关闭（其 close_on_exec 标志被清除）。
 */

#include <string.h>		/* 字符串头文件：主要定义了一些有关字符串操作的嵌入函数 */
#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */
#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/kernel.h>	/* 内核头文件：包含一些内核常用函数的原型定义 */
#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */

#include <fcntl.h>		/* 文件控制头文件：定义文件及其描述符的操作控制常数符号 */
#include <sys/stat.h>		/* 文件状态头文件：含有文件状态结构 stat{} 和常量 */

extern int sys_close(int fd);	/* 关闭文件系统调用（fs/open.c） */

/**
 * dupfd - 复制文件句柄到指定最小编号
 * @fd: 被复制的文件句柄
 * @arg: 新文件句柄允许的最小数值
 *
 * 先校验 fd 与新句柄下限，再从 arg 起在当前进程的文件结构指针数组中查找空闲项。
 * 找到后清除该项的 close_on_exec 标志（exec 时不关闭），使其与原句柄共享同一文件
 * 表项，并把文件引用计数加 1。
 *
 * Return: 成功返回新文件句柄；原句柄无效或找不到空闲句柄时返回出错码
 * （-EBADF、-EINVAL、-EMFILE）。
 */
static int dupfd(unsigned int fd, unsigned int arg)
{
	if (fd >= NR_OPEN || !current->filp[fd])
		return -EBADF;
	if (arg >= NR_OPEN)
		return -EINVAL;
	while (arg < NR_OPEN)
		if (current->filp[arg])
			arg++;
		else
			break;
	if (arg >= NR_OPEN)
		return -EMFILE;
	current->close_on_exec &= ~(1<<arg);
	(current->filp[arg] = current->filp[fd])->f_count++;
	return arg;
}

/**
 * sys_dup2 - 复制文件句柄到指定编号
 * @oldfd: 原文件句柄
 * @newfd: 新文件句柄值
 *
 * 若 newfd 已打开则先关闭，再调用 dupfd() 把 oldfd 复制到 newfd 上，
 * 两个句柄共享同一文件表项。
 *
 * Return: 成功返回新句柄 newfd；失败返回出错码。
 */
int sys_dup2(unsigned int oldfd, unsigned int newfd)
{
	sys_close(newfd);
	return dupfd(oldfd,newfd);
}

/**
 * sys_dup - 复制文件句柄
 * @fildes: 被复制的文件句柄
 *
 * 调用 dupfd() 从 0 开始查找空闲句柄，把 fildes 复制到该句柄上。
 *
 * Return: 成功返回当前最小的未用句柄；失败返回出错码。
 */
int sys_dup(unsigned int fildes)
{
	return dupfd(fildes,0);
}

/**
 * sys_fcntl - 文件控制系统调用
 * @fd: 文件句柄
 * @cmd: 控制命令，取值见 include/fcntl.h
 * @arg: 命令参数，含义随 cmd 而变
 *
 * 先校验 fd，再按 cmd 分派：F_DUPFD 复制句柄；F_GETFD/F_SETFD 读写 close_on_exec 标志；
 * F_GETFL/F_SETFL 读写文件状态和打开模式（仅支持 O_APPEND、O_NONBLOCK）；
 * F_GETLK/F_SETLK/F_SETLKW 文件锁本内核未实现。
 *
 * Return: F_DUPFD 返回新句柄，F_GETFD 返回执行时关闭标志，F_GETFL 返回文件状态和打开模式，
 * F_SETFD/F_SETFL 成功返回 0；fd 无效返回 -EBADF，其余错误或未实现命令返回 -1。
 */
int sys_fcntl(unsigned int fd, unsigned int cmd, unsigned long arg)
{	
	struct file * filp;

	if (fd >= NR_OPEN || !(filp = current->filp[fd]))
		return -EBADF;
	switch (cmd) {
		case F_DUPFD:		/* 复制文件句柄 */
			return dupfd(fd,arg);
		case F_GETFD:		/* 取文件句柄的执行时关闭标志 */
			return (current->close_on_exec>>fd)&1;
		case F_SETFD:		/* 设置执行时关闭标志 */
			if (arg&1)
				current->close_on_exec |= (1<<fd);
			else
				current->close_on_exec &= ~(1<<fd);
			return 0;
		case F_GETFL:		/* 取文件状态标志和打开模式 */
			return filp->f_flags;
		case F_SETFL:		/* 设置文件状态标志（追加、非阻塞标志） */
			filp->f_flags &= ~(O_APPEND | O_NONBLOCK);
			filp->f_flags |= arg & (O_APPEND | O_NONBLOCK);
			return 0;
		case F_GETLK:	case F_SETLK:	case F_SETLKW:	/* 未实现 */
			return -1;
		default:
			return -1;
	}
}
