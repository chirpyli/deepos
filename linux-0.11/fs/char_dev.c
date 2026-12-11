/*
 *  linux/fs/char_dev.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 字符设备文件数据读写：
 * 本文件包含字符设备文件的读写函数。字符设备按字节流访问，与块设备不同，
 * 每次读写都直接调用具体设备的驱动程序，不经过高速缓冲区。
 *
 * 主要函数有：
 *   rw_ttyx()   - 串口终端设备读写函数（主设备号 4）；
 *   rw_tty()    - 控制终端读写函数（主设备号 5），带进程控制终端检查；
 *   rw_memory() - 内存设备读写函数（主设备号 1），按子设备号分派；
 *   rw_char()   - 字符设备读写处理的入口函数，由字符设备读写函数指针表
 *                 根据主设备号选择具体的处理函数。
 * 设备号的高字节是主设备号，低字节是子设备号，由 MAJOR()/MINOR() 取得。
 */

#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */
#include <sys/types.h>		/* 类型头文件：定义了基本的系统数据类型 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/kernel.h>	/* 内核头文件：包含一些内核常用函数的原型定义 */

#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */
#include <asm/io.h>		/* io 头文件：定义硬件端口输入/输出宏 */

extern int tty_read(unsigned minor,char * buf,int count);	/* 终端读 */
extern int tty_write(unsigned minor,char * buf,int count);	/* 终端写 */

/* 定义字符设备读写函数指针类型。参数依次为读写方向、子设备号、缓冲区、字节数、读写位置 */
typedef (*crw_ptr)(int rw,unsigned minor,char * buf,int count,off_t * pos);

/**
 * rw_ttyx - 串口终端设备读写
 * @rw: 读写方向，READ 或 WRITE
 * @minor: 子设备号，即终端号
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针，串口终端不使用
 *
 * 根据读写方向直接调用 tty_read() 或 tty_write()，不经过高速缓冲区。
 *
 * Return: 返回 tty_read()/tty_write() 的实际读写字节数。
 */
static int rw_ttyx(int rw,unsigned minor,char * buf,int count,off_t * pos)
{
	return ((rw==READ)?tty_read(minor,buf,count):
		tty_write(minor,buf,count));
}

/**
 * rw_tty - 控制终端读写
 * @rw: 读写方向，READ 或 WRITE
 * @minor: 子设备号，此处忽略，实际使用进程的控制终端号
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 与 rw_ttyx() 相同，但先检查当前进程是否有控制终端，再用 current->tty 作为
 * 子设备号调用 rw_ttyx()。
 *
 * Return: 成功返回实际读写字节数；当前进程没有控制终端时返回 -EPERM。
 */
static int rw_tty(int rw,unsigned minor,char * buf,int count, off_t * pos)
{
	if (current->tty<0)
		return -EPERM;
	return rw_ttyx(rw,current->tty,buf,count,pos);
}

/**
 * rw_ram - 内存数据设备读写（未实现）
 * @rw: 读写方向
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 该设备尚未实现，不做任何数据传送。
 *
 * Return: 始终返回 -EIO。
 */
static int rw_ram(int rw,char * buf, int count, off_t *pos)
{
	return -EIO;
}

/**
 * rw_mem - 物理内存设备读写（未实现）
 * @rw: 读写方向
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 该设备尚未实现，不做任何数据传送。
 *
 * Return: 始终返回 -EIO。
 */
static int rw_mem(int rw,char * buf, int count, off_t * pos)
{
	return -EIO;
}

/**
 * rw_kmem - 内核虚拟内存设备读写（未实现）
 * @rw: 读写方向
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 该设备尚未实现，不做任何数据传送。
 *
 * Return: 始终返回 -EIO。
 */
static int rw_kmem(int rw,char * buf, int count, off_t * pos)
{
	return -EIO;
}

/**
 * rw_port - I/O 端口读写
 * @rw: 读写方向，READ 或 WRITE
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针，其初值作为起始端口地址，返回时更新
 *
 * 对端口地址小于 64K 的字节逐个读写：读时用 inb() 从端口取一字节放入用户缓冲区，
 * 写时用 outb() 把用户缓冲区的一字节写到端口。最后统计实际读写字节数并更新 pos。
 *
 * Return: 返回实际读写的字节数。
 */
static int rw_port(int rw,char * buf, int count, off_t * pos)
{
	int i=*pos;

	while (count-->0 && i<65536) {
		if (rw==READ)
			put_fs_byte(inb(i),buf++);
		else
			outb(get_fs_byte(buf++),i);
		i++;				/* 指向下一个端口 */
	}
	i -= *pos;
	*pos += i;
	return i;
}

/**
 * rw_memory - 内存设备读写分派
 * @rw: 读写方向，READ 或 WRITE
 * @minor: 子设备号，决定具体设备
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 按子设备号分派：0 为内存数据（rw_ram）、1 为物理内存（rw_mem）、2 为内核虚拟内存
 * （rw_kmem）、3 为空设备（读返回 0、写返回 count）、4 为 I/O 端口（rw_port）。
 *
 * Return: 成功返回对应处理函数的实际读写字节数；未知子设备号返回 -EIO。
 */
static int rw_memory(int rw, unsigned minor, char * buf, int count, off_t * pos)
{
	switch(minor) {
		case 0:
			return rw_ram(rw,buf,count,pos);
		case 1:
			return rw_mem(rw,buf,count,pos);
		case 2:
			return rw_kmem(rw,buf,count,pos);
		case 3:
			return (rw==READ)?0:count;	/* rw_null */
		case 4:
			return rw_port(rw,buf,count,pos);
		default:
			return -EIO;
	}
}

/* 定义系统中设备种类数，即字符设备读写函数指针表的项数 */
#define NRDEVS ((sizeof (crw_table))/(sizeof (crw_ptr)))

/* 字符设备读写函数指针表，表项下标即为主设备号 */
static crw_ptr crw_table[]={
	NULL,		/* nodev */
	rw_memory,	/* /dev/mem etc */
	NULL,		/* /dev/fd */
	NULL,		/* /dev/hd */
	rw_ttyx,	/* /dev/ttyx */
	rw_tty,		/* /dev/tty */
	NULL,		/* /dev/lp */
	NULL};		/* unnamed pipes */

/**
 * rw_char - 字符设备读写入口
 * @rw: 读写方向，READ 或 WRITE
 * @dev: 设备号，高字节为主设备号、低字节为子设备号
 * @buf: 用户空间缓冲区地址
 * @count: 要读写的字节数
 * @pos: 读写位置指针
 *
 * 以主设备号查 crw_table[] 得到对应的读写函数并调用之，子设备号作为参数传入。
 *
 * Return: 成功返回实际读写字节数；主设备号越界或该设备无处理函数时返回 -ENODEV。
 */
int rw_char(int rw,int dev, char * buf, int count, off_t * pos)
{
	crw_ptr call_addr;

	if (MAJOR(dev)>=NRDEVS)
		return -ENODEV;
	if (!(call_addr=crw_table[MAJOR(dev)]))
		return -ENODEV;
	return call_addr(rw,MINOR(dev),buf,count,pos);
}
