/*
 *  linux/fs/file_dev.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 普通文件数据读写：
 * 本文件包含 file_read() 和 file_write() 两个函数，也是系统调用 read()
 * 和 write() 的底层实现，用于对普通文件进行读写操作。
 *
 * 与 block_dev.c 中的函数不同，本文件中的函数通过文件路径名方式操作：
 * 参数给出的是文件 i 节点和文件结构指针，通过 i 节点中的信息取得对应的
 * 设备号，由 file 结构取得文件当前的读写偏移位置。而 block_dev.c 中的
 * 函数则直接在参数中指定设备号与读写位置，用于对块设备文件进行操作。
 */

#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */
#include <fcntl.h>		/* 文件控制头文件：用于文件及其描述符的操作控制常数符号的定义 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/kernel.h>	/* 内核头文件：包含一些内核常用函数的原型定义 */
#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */

#define MIN(a,b) (((a)<(b))?(a):(b))	/* 取 a,b 中的最小值 */
#define MAX(a,b) (((a)>(b))?(a):(b))	/* 取 a,b 中的最大值 */

/**
 * file_read - 从普通文件或目录文件中读取数据
 * @inode: 文件 i 节点，提供设备号
 * @filp: 文件结构，提供并更新读写偏移 f_pos
 * @buf: 用户空间缓冲区地址
 * @count: 需要读取的字节数
 *
 * 由当前偏移算出文件内数据块号，用 bmap() 取得对应物理块号，再用 bread() 读入
 * 高速缓冲区并拷贝到用户缓冲区；若该块不存在则用 0 填充。读完更新 i 节点的访问时间。
 *
 * Return: 成功返回实际读取的字节数；参数无效或读块失败时返回 -ERROR。
 */
int file_read(struct m_inode * inode, struct file * filp, char * buf, int count)
{
	int left,chars,nr;
	struct buffer_head * bh;

	if ((left=count)<=0)		/* 首先检查参数的有效性 */
		return 0;
	while (left) {			/* 循环读取，直到数据全部读出或到达文件末尾 */
		if (nr = bmap(inode,(filp->f_pos)/BLOCK_SIZE)) {
			if (!(bh=bread(inode->i_dev,nr)))
				break;
		} else
			bh = NULL;
		nr = filp->f_pos % BLOCK_SIZE;	/* 文件偏移在数据块中的偏移值 */
		chars = MIN( BLOCK_SIZE-nr , left );	/* 本块可读取的字节数 */
		filp->f_pos += chars;	/* 调整文件读写指针 */
		left -= chars;
		if (bh) {		/* 若缓冲区存在，则拷贝数据到用户空间 */
			char * p = nr + bh->b_data;
			while (chars-->0)
				put_fs_byte(*(p++),buf++);
			brelse(bh);
		} else {		/* 否则用 0 填充用户缓冲区 */
			while (chars-->0)
				put_fs_byte(0,buf++);
		}
	}
	inode->i_atime = CURRENT_TIME;	/* 修改该 i 节点的访问时间为当前时间 */
	return (count-left)?(count-left):-ERROR;
}

/**
 * file_write - 向普通文件或目录文件中写入数据
 * @inode: 文件 i 节点，提供设备号并记录大小和时间
 * @filp: 文件结构，提供读写偏移和追加标志
 * @buf: 用户空间缓冲区地址
 * @count: 需要写入的字节数
 *
 * 根据当前偏移定位数据块，不存在时用 create_block() 申请新块；把用户数据拷贝到
 * 高速缓冲区并置脏，必要时更新文件大小。写完后更新 i_mtime；非追加方式还更新
 * f_pos 和 i_ctime。
 *
 * Return: 成功返回实际写入的字节数；申请块或读块失败时返回 -1。
 */
int file_write(struct m_inode * inode, struct file * filp, char * buf, int count)
{
	off_t pos;
	int block,c;
	struct buffer_head * bh;
	char * p;
	int i=0;

/*
 * ok, append may not work when many processes are writing at the same time
 * but so what. That way leads to madness anyway.
 */
	if (filp->f_flags & O_APPEND)
		pos = inode->i_size;	/* 若是向文件尾部追加数据，则从文件末尾开始写 */
	else
		pos = filp->f_pos;
	while (i<count) {		/* 循环写入，直到数据全部写入 */
		if (!(block = create_block(inode,pos/BLOCK_SIZE)))
			break;
		if (!(bh=bread(inode->i_dev,block)))
			break;
		c = pos % BLOCK_SIZE;	/* 文件偏移在数据块中的偏移值 */
		p = c + bh->b_data;	/* p 指向块内开始写入的位置 */
		bh->b_dirt = 1;		/* 置缓冲区已修改（脏）标志 */
		c = BLOCK_SIZE-c;	/* 本块中还可写入的字节数 */
		if (c > count-i) c = count-i;
		pos += c;		/* 调整文件读写指针 */
		if (pos > inode->i_size) {	/* 若写入后位置超过原文件大小，则更新文件大小 */
			inode->i_size = pos;
			inode->i_dirt = 1;
		}
		i += c;			/* 累计写入字节数 */
		while (c-->0)
			*(p++) = get_fs_byte(buf++);
		brelse(bh);
	}
	inode->i_mtime = CURRENT_TIME;	/* 修改 i 节点的修改时间为当前时间 */
	if (!(filp->f_flags & O_APPEND)) {
		filp->f_pos = pos;
		inode->i_ctime = CURRENT_TIME;
	}
	return (i?i:-1);		/* 返回实际写入的字节数；若为 0 则返回 -1 */
}
