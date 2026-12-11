/*
 *  linux/fs/stat.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件状态信息：
 * 本文件实现取得文件状态信息的系统调用 stat() 和 fstat()，并把信息保存
 * 到用户的文件状态结构缓冲区中。stat() 是利用文件名取得信息，而 fstat()
 * 是使用文件句柄（描述符）来取得信息。两者最终都调用 cp_stat() 完成复制。
 */

#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */
#include <sys/stat.h>		/* 文件状态头文件：含有文件状态结构 stat{} 和常量 */

#include <linux/fs.h>		/* 文件系统头文件：定义文件表结构（file、m_inode 等） */
#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/kernel.h>	/* 内核头文件：包含一些内核常用函数的原型定义 */
#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */

/**
 * cp_stat - 复制 i 节点状态信息到用户缓冲区
 * @inode: 文件 i 节点
 * @statbuf: 用户数据段中 struct stat 缓冲区指针
 *
 * 先用 verify_area() 验证用户缓冲区，再把 inode 的设备号、i 节点号、权限、链接数、
 * 属主、大小和时间等字段填入内核临时结构 tmp，最后逐字节复制到用户缓冲区。
 */
static void cp_stat(struct m_inode * inode, struct stat * statbuf)
{
	struct stat tmp;
	int i;

	verify_area(statbuf,sizeof (* statbuf));
	tmp.st_dev = inode->i_dev;	/* 文件所在的设备号 */
	tmp.st_ino = inode->i_num;	/* 文件 i 节点号 */
	tmp.st_mode = inode->i_mode;	/* 文件属性 */
	tmp.st_nlink = inode->i_nlinks;	/* 文件的连接数 */
	tmp.st_uid = inode->i_uid;	/* 文件的用户 id */
	tmp.st_gid = inode->i_gid;	/* 文件的组 id */
	tmp.st_rdev = inode->i_zone[0];	/* 设备号（如果是特殊字符或块设备文件） */
	tmp.st_size = inode->i_size;	/* 文件字节长度（如果文件是常规文件） */
	tmp.st_atime = inode->i_atime;	/* 最后访问时间 */
	tmp.st_mtime = inode->i_mtime;	/* 最后修改时间 */
	tmp.st_ctime = inode->i_ctime;	/* 最后 i 节点修改时间 */
	for (i=0 ; i<sizeof (tmp) ; i++)	/* 把状态信息复制到用户缓冲区 */
		put_fs_byte(((char *) &tmp)[i],&((char *) statbuf)[i]);
}

/**
 * sys_stat - 按文件名取得文件状态信息
 * @filename: 指定的文件名
 * @statbuf: 存放状态信息的用户缓冲区指针
 *
 * 用 namei() 取得路径对应的 i 节点，调用 cp_stat() 把状态信息复制到用户缓冲区，
 * 然后释放该 i 节点。
 *
 * Return: 成功返回 0；找不到文件时返回 -ENOENT。
 */
int sys_stat(char * filename, struct stat * statbuf)
{
	struct m_inode * inode;

	if (!(inode=namei(filename)))
		return -ENOENT;
	cp_stat(inode,statbuf);
	iput(inode);
	return 0;
}

/**
 * sys_fstat - 按文件句柄取得文件状态信息
 * @fd: 指定的文件句柄（描述符）
 * @statbuf: 存放状态信息的用户缓冲区指针
 *
 * 由 fd 取得文件结构和 i 节点，再用 cp_stat() 把状态信息复制到用户缓冲区。
 *
 * Return: 成功返回 0；fd 越界、文件结构或 i 节点为空时返回 -EBADF。
 */
int sys_fstat(unsigned int fd, struct stat * statbuf)
{
	struct file * f;
	struct m_inode * inode;

	if (fd >= NR_OPEN || !(f=current->filp[fd]) || !(inode=f->f_inode))
		return -EBADF;
	cp_stat(inode,statbuf);
	return 0;
}
