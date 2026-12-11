/*
 *  linux/fs/open.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件打开与关闭、文件属性操作相关的系统调用。
 *
 * 本文件包含：
 *   sys_ustat()  - 查询文件系统统计信息（0.11 中未实现，仅返回 -ENOSYS）；
 *   sys_utime()  - 修改文件的访问时间和修改时间；
 *   sys_access() - 按真实用户/组 ID 检查文件存取权限；
 *   sys_chdir()  - 改变当前工作目录；
 *   sys_chroot() - 改变进程的根目录；
 *   sys_chmod()  - 修改文件权限；
 *   sys_chown()  - 修改文件属主/属组；
 *   sys_open()   - 打开或创建文件，返回文件描述符；
 *   sys_creat()  - 创建文件，等价于以 O_CREAT|O_TRUNC 调用 open()；
 *   sys_close()  - 关闭文件描述符。
 */

#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <utime.h>
#include <sys/stat.h>

#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/kernel.h>
#include <asm/segment.h>

/**
 * sys_ustat - 查询文件系统统计信息（未实现）
 * @dev: 设备号
 * @ubuf: 用户空间统计信息缓冲区
 *
 * Linux 0.11 尚未实现该系统调用。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_ustat(int dev, struct ustat * ubuf)
{
	return -ENOSYS;
}

/**
 * sys_utime - 修改文件的访问时间和修改时间
 * @filename: 文件路径名
 * @times: 用户空间时间缓冲区；为 NULL 时使用当前时间
 *
 * 由文件名取得 i 节点，从用户空间取时间值写入 i_atime/i_mtime，置 i_dirt 后释放 i 节点。
 *
 * Return: 成功返回 0；找不到文件时返回 -ENOENT。
 */
int sys_utime(char * filename, struct utimbuf * times)
{
	struct m_inode * inode;
	long actime,modtime;

	if (!(inode=namei(filename)))
		return -ENOENT;
	if (times) {
		/* 从用户空间取出时间值，注意不能直接解引用用户指针 */
		actime = get_fs_long((unsigned long *) &times->actime);
		modtime = get_fs_long((unsigned long *) &times->modtime);
	} else
		actime = modtime = CURRENT_TIME;
	inode->i_atime = actime;
	inode->i_mtime = modtime;
	inode->i_dirt = 1;
	iput(inode);
	return 0;
}

/*
 * XXX should we use the real or effective uid?  BSD uses the real uid,
 * so as to make this call useful to setuid programs.
 */
/**
 * sys_access - 按真实用户/组 ID 检查文件存取权限
 * @filename: 文件路径名
 * @mode: 权限检查位，仅最低 3 位有效（R_OK/W_OK/X_OK）
 *
 * 与 permission() 不同，这里使用进程的真实 uid/gid，使 setuid 程序能检查调用者的
 * 实际权限；超级用户对执行权限有例外。
 *
 * Return: 有权限返回 0；文件不存在或无权限返回 -EACCES。
 */
int sys_access(const char * filename,int mode)
{
	struct m_inode * inode;
	int res, i_mode;

	mode &= 0007;
	if (!(inode=namei(filename)))
		return -EACCES;
	i_mode = res = inode->i_mode & 0777;
	iput(inode);
	if (current->uid == inode->i_uid)
		res >>= 6;
	else if (current->gid == inode->i_gid)
		res >>= 6;		/* 原代码如此：组权限位实际在 3~5 位，这里保留不改 */
	if ((res & 0007 & mode) == mode)
		return 0;
	/*
	 * XXX we are doing this test last because we really should be
	 * swapping the effective with the real user id (temporarily),
	 * and then calling suser() routine.  If we do call the
	 * suser() routine, it needs to be called last. 
	 */
	/*
	 * 这里把超级用户检查放在最后，因为严格来说应当先临时交换有效用户 ID
	 * 与真实用户 ID，再调用 suser()；若确实要调用 suser()，它必须放在最后。
	 */
	if ((!current->uid) &&
	    (!(mode & 1) || (i_mode & 0111)))
		return 0;
	return -EACCES;
}

/**
 * sys_chdir - 改变当前工作目录
 * @filename: 目标目录路径名
 *
 * 取得路径对应的 i 节点，确认是目录后释放原 pwd 并替换 current->pwd。
 *
 * Return: 成功返回 0；找不到路径返回 -ENOENT，目标不是目录返回 -ENOTDIR。
 */
int sys_chdir(const char * filename)
{
	struct m_inode * inode;

	if (!(inode = namei(filename)))
		return -ENOENT;
	if (!S_ISDIR(inode->i_mode)) {
		iput(inode);
		return -ENOTDIR;
	}
	iput(current->pwd);
	current->pwd = inode;
	return (0);
}

/**
 * sys_chroot - 改变进程根目录
 * @filename: 目标目录路径名
 *
 * 取得路径对应的 i 节点，确认是目录后释放原 root 并替换 current->root。
 *
 * Return: 成功返回 0；找不到路径返回 -ENOENT，目标不是目录返回 -ENOTDIR。
 */
int sys_chroot(const char * filename)
{
	struct m_inode * inode;

	if (!(inode=namei(filename)))
		return -ENOENT;
	if (!S_ISDIR(inode->i_mode)) {
		iput(inode);
		return -ENOTDIR;
	}
	iput(current->root);
	current->root = inode;
	return (0);
}

/**
 * sys_chmod - 修改文件权限
 * @filename: 文件路径名
 * @mode: 新的权限/标志位
 *
 * 仅文件属主（有效用户 ID 相符）或超级用户可修改；只替换 i_mode 的低 12 位，
 * 保留文件类型等高 4 位。
 *
 * Return: 成功返回 0；找不到文件返回 -ENOENT，权限不足返回 -EACCES。
 */
int sys_chmod(const char * filename,int mode)
{
	struct m_inode * inode;

	if (!(inode=namei(filename)))
		return -ENOENT;
	if ((current->euid != inode->i_uid) && !suser()) {
		iput(inode);
		return -EACCES;
	}
	inode->i_mode = (mode & 07777) | (inode->i_mode & ~07777);
	inode->i_dirt = 1;
	iput(inode);
	return 0;
}

/**
 * sys_chown - 修改文件属主和属组
 * @filename: 文件路径名
 * @uid: 新的用户 ID
 * @gid: 新的组 ID
 *
 * 只有超级用户可以调用；把 i 节点的 i_uid/i_gid 改为给定值并置 i_dirt。
 *
 * Return: 成功返回 0；找不到文件返回 -ENOENT，调用者非超级用户返回 -EACCES。
 */
int sys_chown(const char * filename,int uid,int gid)
{
	struct m_inode * inode;

	if (!(inode=namei(filename)))
		return -ENOENT;
	if (!suser()) {
		iput(inode);
		return -EACCES;
	}
	inode->i_uid=uid;
	inode->i_gid=gid;
	inode->i_dirt=1;
	iput(inode);
	return 0;
}

/**
 * sys_open - 打开或创建文件
 * @filename: 文件路径名
 * @flag: 打开标志
 * @mode: 创建文件时的权限
 *
 * 先在进程描述符表和系统文件表中各找空闲项，再由 open_namei() 取得 i 节点。打开
 * 字符设备时处理控制终端的特殊情况，打开块设备时检查软盘是否更换，最后初始化
 * 文件结构并返回描述符。
 *
 * Return: 成功返回文件描述符；无空闲表项或打开失败返回负的错误码。
 */
int sys_open(const char * filename,int flag,int mode)
{
	struct m_inode * inode;
	struct file * f;
	int i,fd;

	mode &= 0777 & ~current->umask;
	for(fd=0 ; fd<NR_OPEN ; fd++)
		if (!current->filp[fd])
			break;			/* 找空闲的文件描述符项 */
	if (fd>=NR_OPEN)
		return -EINVAL;
	current->close_on_exec &= ~(1<<fd);
	f=0+file_table;
	for (i=0 ; i<NR_FILE ; i++,f++)
		if (!f->f_count) break;		/* 在系统文件表中找空闲项 */
	if (i>=NR_FILE)
		return -EINVAL;
	(current->filp[fd]=f)->f_count++;
	if ((i=open_namei(filename,flag,mode,&inode))<0) {
		/* 打开失败，撤销刚才占用的文件描述符和文件表项 */
		current->filp[fd]=NULL;
		f->f_count=0;
		return i;
	}
/* ttys are somewhat special (ttyxx major==4, tty major==5) */
/* 字符设备中终端比较特殊（ttyxx 主设备号 4，tty 主设备号 5） */
	if (S_ISCHR(inode->i_mode))
		if (MAJOR(inode->i_zone[0])==4) {
			/* 打开终端设备：若进程是会话首领且尚未有终端，则设置控制终端 */
			if (current->leader && current->tty<0) {
				current->tty = MINOR(inode->i_zone[0]);
				tty_table[current->tty].pgrp = current->pgrp;
			}
		} else if (MAJOR(inode->i_zone[0])==5)
			if (current->tty<0) {
				/* 未设置控制终端时，不允许打开 /dev/tty */
				iput(inode);
				current->filp[fd]=NULL;
				f->f_count=0;
				return -EPERM;
			}
/* Likewise with block-devices: check for floppy_change */
/* 块设备同理：需要检查软盘是否被更换 */
	if (S_ISBLK(inode->i_mode))
		check_disk_change(inode->i_zone[0]);
	f->f_mode = inode->i_mode;
	f->f_flags = flag;
	f->f_count = 1;
	f->f_inode = inode;
	f->f_pos = 0;
	return (fd);
}

/**
 * sys_creat - 创建文件
 * @pathname: 文件路径名
 * @mode: 创建文件时的权限
 *
 * 等价于以 O_CREAT|O_TRUNC 标志调用 sys_open()。
 *
 * Return: 成功返回文件描述符；失败返回 sys_open() 的错误码。
 */
int sys_creat(const char * pathname, int mode)
{
	return sys_open(pathname, O_CREAT | O_TRUNC, mode);
}

/**
 * sys_close - 关闭文件描述符
 * @fd: 要关闭的文件描述符
 *
 * 清除 close_on_exec 位并释放描述符项；递减文件结构的引用计数，减到 0 时用
 * iput() 释放对应的 i 节点。
 *
 * Return: 成功返回 0；fd 越界或对应文件结构为空时返回 -EINVAL。
 */
int sys_close(unsigned int fd)
{	
	struct file * filp;

	if (fd >= NR_OPEN)
		return -EINVAL;
	current->close_on_exec &= ~(1<<fd);
	if (!(filp = current->filp[fd]))
		return -EINVAL;
	current->filp[fd] = NULL;
	if (filp->f_count == 0)
		panic("Close: file count is 0");
	if (--filp->f_count)
		return (0);		/* 还有别的进程在使用该文件结构 */
	iput(filp->f_inode);
	return (0);
}
