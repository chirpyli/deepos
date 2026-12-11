/*
 *  linux/fs/ioctl.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 输入/输出控制：
 * 本文件实现了输入/输出控制系统调用 ioctl()。ioctl() 函数可以看作是包罗
 * 万象的设备驱动程序 ioctl 函数的接口函数。该函数先调用文件句柄指定设备
 * 文件的驱动程序中的 IO 控制函数，主要调用 tty 字符设备的 tty_ioctl()
 * 函数，对终端的 I/O 进行控制。
 *
 * 在编制用户程序时通常采用 POSIX.1 标准定义的 termios 相关函数来设置
 * tty 设备属性（参见 include/termios.h 文件最后部分）。这些函数（如
 * tcflow()）在编译环境的函数库 libc.a 中实现，并且通过系统调用还是执行
 * 了本文件中的 ioctl() 函数。
 */

#include <string.h>		/* 字符串头文件：主要定义了一些有关字符串操作的嵌入函数 */
#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */
#include <sys/stat.h>		/* 文件状态头文件：含有文件状态结构 stat{} 和常量 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */

extern int tty_ioctl(int dev, int cmd, int arg);	/* chr_drv/tty_ioctl.c */

/* 定义输入输出控制 ioctl 函数指针类型 */
typedef int (*ioctl_ptr)(int dev,int cmd,int arg);

/* 取系统中设备种数的宏 */
#define NRDEVS ((sizeof (ioctl_table))/(sizeof (ioctl_ptr)))

/* ioctl 操作函数指针表 */
static ioctl_ptr ioctl_table[]={
	NULL,		/* nodev */
	NULL,		/* /dev/mem */
	NULL,		/* /dev/fd */
	NULL,		/* /dev/hd */
	tty_ioctl,	/* /dev/ttyx */
	tty_ioctl,	/* /dev/tty */
	NULL,		/* /dev/lp */
	NULL};		/* named pipes */
	

/**
 * sys_ioctl - 输入/输出控制系统调用
 * @fd: 文件描述符
 * @cmd: 命令码
 * @arg: 命令参数
 *
 * 先校验 fd 并确认对应文件是字符或块设备文件，再由 i 节点取设备号，通过
 * ioctl_table[] 找到对应设备的 ioctl 处理函数并调用。
 *
 * Return: 成功返回设备处理函数的结果；fd 无效返回 -EBADF，文件类型不符返回 -EINVAL，
 * 主设备号越界返回 -ENODEV，无对应处理函数返回 -ENOTTY。
 */
int sys_ioctl(unsigned int fd, unsigned int cmd, unsigned long arg)
{	
	struct file * filp;
	int dev,mode;

	if (fd >= NR_OPEN || !(filp = current->filp[fd]))
		return -EBADF;
	mode=filp->f_inode->i_mode;
	if (!S_ISCHR(mode) && !S_ISBLK(mode))
		return -EINVAL;
	dev = filp->f_inode->i_zone[0];
	if (MAJOR(dev) >= NRDEVS)
		return -ENODEV;
	if (!ioctl_table[MAJOR(dev)])
		return -ENOTTY;
	return ioctl_table[MAJOR(dev)](dev,cmd,arg);
}
