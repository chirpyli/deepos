/*
 *  linux/fs/pipe.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 管道文件读写：
 * 管道操作是进程间通信最基本的方式。本文件包含管道文件读写函数
 * read_pipe() 和 write_pipe()，同时实现了创建无名管道的系统调用 sys_pipe()。
 * 这两个函数也是系统调用 read() 和 write() 的底层实现，并在 read_write.c
 * 中被使用。
 *
 * 在创建一个管道时，程序会申请一个管道 i 节点，并为管道分配一页内存
 * （4KB）。管道 i 节点的 i_size 字段中被设置为指向管道缓冲区的指针，
 * 管道数据的头部指针保存在 i_zone[0] 中，而尾部指针保存在 i_zone[1] 中。
 * 管道缓冲区是一个环形缓冲区，其大小由 PIPE_SIZE 表示。
 */

#include <signal.h>		/* 信号头文件：定义信号符号常量、信号结构及操作函数原型 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/mm.h>	/* for get_free_page */	/* 内存管理头文件：包含页面长度定义和页面释放函数原型 */
#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */

/**
 * read_pipe - 从管道读取数据
 * @inode: 管道对应的 i 节点
 * @buf: 用户数据缓冲区指针
 * @count: 要读取的字节数
 *
 * 管道空时唤醒写进程并睡眠等待；若已无写进程（i_count != 2）则返回。有数据时按环形
 * 缓冲区尾部指针计算可读字节数，拷贝到用户缓冲区并回绕尾指针，最后唤醒等待者。
 *
 * Return: 返回实际读取的字节数。
 */
int read_pipe(struct m_inode * inode, char * buf, int count)
{
	int chars, size, read = 0;

	while (count>0) {
		while (!(size=PIPE_SIZE(*inode))) {	/* 若管道中数据长度为 0，则等待 */
			wake_up(&inode->i_wait);
			if (inode->i_count != 2) /* are there any writers? */
				return read;
			sleep_on(&inode->i_wait);
		}
		chars = PAGE_SIZE-PIPE_TAIL(*inode);	/* 管道尾部到缓冲区末端的字节数 */
		if (chars > count)
			chars = count;
		if (chars > size)
			chars = size;
		count -= chars;
		read += chars;
		size = PIPE_TAIL(*inode);
		PIPE_TAIL(*inode) += chars;
		PIPE_TAIL(*inode) &= (PAGE_SIZE-1);	/* 环形缓冲区指针回绕 */
		while (chars-->0)
			put_fs_byte(((char *)inode->i_size)[size++],buf++);
	}
	wake_up(&inode->i_wait);	/* 唤醒等待该管道 i 节点的进程 */
	return read;			/* 返回实际读取的字节数 */
}
	
/**
 * write_pipe - 向管道写入数据
 * @inode: 管道对应的 i 节点
 * @buf: 用户数据缓冲区指针
 * @count: 要写入的字节数
 *
 * 管道满时唤醒读进程并睡眠等待；若已无读进程（i_count != 2）则向当前进程发送
 * SIGPIPE 信号。有空间时按环形缓冲区头部指针计算可写字节数，把用户数据拷入管道
 * 缓冲区并回绕头指针，最后唤醒等待者。
 *
 * Return: 成功返回实际写入的字节数；无读者且未写入任何数据时返回 -1。
 */
int write_pipe(struct m_inode * inode, char * buf, int count)
{
	int chars, size, written = 0;

	while (count>0) {
		while (!(size=(PAGE_SIZE-1)-PIPE_SIZE(*inode))) {	/* 若管道已满，则等待 */
			wake_up(&inode->i_wait);
			if (inode->i_count != 2) { /* no readers */
				current->signal |= (1<<(SIGPIPE-1));
				return written?written:-1;
			}
			sleep_on(&inode->i_wait);
		}
		chars = PAGE_SIZE-PIPE_HEAD(*inode);	/* 管道头部到缓冲区末端的字节数 */
		if (chars > count)
			chars = count;
		if (chars > size)
			chars = size;
		count -= chars;
		written += chars;
		size = PIPE_HEAD(*inode);
		PIPE_HEAD(*inode) += chars;
		PIPE_HEAD(*inode) &= (PAGE_SIZE-1);	/* 环形缓冲区指针回绕 */
		while (chars-->0)
			((char *)inode->i_size)[size++]=get_fs_byte(buf++);
	}
	wake_up(&inode->i_wait);	/* 唤醒等待该管道 i 节点的进程 */
	return written;			/* 返回实际写入的字节数 */
}

/**
 * sys_pipe - 创建无名管道
 * @fildes: 用户空间文件句柄数组，fildes[0] 为读端、fildes[1] 为写端
 *
 * 依次在系统文件表和当前进程描述符表中各申请两个空闲项，再申请一个管道 i 节点
 * 及一页内存作为管道缓冲区；把两个文件结构分别设为只读和只写，并指向同一个管道
 * i 节点，最后将句柄写回用户数组。任一步失败都会回滚已占用的资源。
 *
 * Return: 成功返回 0；资源不足时返回 -1。
 */
int sys_pipe(unsigned long * fildes)
{
	struct m_inode * inode;
	struct file * f[2];
	int fd[2];
	int i,j;

	j=0;
	for(i=0;j<2 && i<NR_FILE;i++)	/* 在文件表中找两个空闲表项 */
		if (!file_table[i].f_count)
			(f[j++]=i+file_table)->f_count++;
	if (j==1)
		f[0]->f_count=0;	/* 若只找到一个空闲表项，则将其释放 */
	if (j<2)
		return -1;
	j=0;
	for(i=0;j<2 && i<NR_OPEN;i++)	/* 在当前进程描述符表中找两个空闲项 */
		if (!current->filp[i]) {
			current->filp[ fd[j]=i ] = f[j];
			j++;
		}
	if (j==1)
		current->filp[fd[0]]=NULL;	/* 若只找到一个空闲项，则将其释放 */
	if (j<2) {
		f[0]->f_count=f[1]->f_count=0;
		return -1;
	}
	if (!(inode=get_pipe_inode())) {	/* 申请一个管道 i 节点及一页缓冲区 */
		current->filp[fd[0]] =
			current->filp[fd[1]] = NULL;
		f[0]->f_count = f[1]->f_count = 0;
		return -1;
	}
	f[0]->f_inode = f[1]->f_inode = inode;
	f[0]->f_pos = f[1]->f_pos = 0;
	f[0]->f_mode = 1;		/* read */
	f[1]->f_mode = 2;		/* write */
	put_fs_long(fd[0],0+fildes);	/* 把两个描述符复制到用户数组 */
	put_fs_long(fd[1],1+fildes);
	return 0;
}
