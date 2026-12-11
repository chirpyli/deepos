/*
 *  linux/fs/block_dev.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 块设备文件数据读写：
 * 本文件提供 block_read() 和 block_write() 两个底层函数，用于对块设备
 * （如硬盘、软盘）上的原始数据进行读写。它们是系统调用 read()/write()
 * 在块设备文件上的最终实现，其它地方不会直接引用这两个函数。
 *
 * 块设备以块（BLOCK_SIZE，即 1024 字节）为单位寻址，因此函数先把文件内
 * 的偏移量 pos 分解为块号 block 和块内偏移 offset，再借助缓冲区管理函数
 * bread()/breada() 把对应的数据块读入高速缓冲区，在缓冲区与用户空间之间
 * 拷贝数据，最后把缓冲区标记为已修改（脏）并释放。
 */

#include <errno.h>		/* 错误号头文件：包含系统中各种出错号 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */
#include <linux/kernel.h>	/* 内核头文件：包含一些内核常用函数的原型定义 */
#include <asm/segment.h>	/* 段操作头文件：定义有关段寄存器操作的内联函数 */
#include <asm/system.h>		/* 系统头文件：定义设置或修改描述符/中断门等宏 */

/**
 * block_write - 向块设备文件的指定偏移处写入数据
 * @dev: 设备号
 * @pos: 设备文件中偏移量指针，写入后更新
 * @buf: 用户空间缓冲区地址
 * @count: 要写入的字节数
 *
 * 块设备以块为单位读写，先把 pos 分解为块号 block 和块内偏移 offset。一次写不满整块时
 * 先用 breada() 读出该块并预读后两块，修改部分数据后置脏写回；否则用 getblk() 直接
 * 申请整块写入。数据从用户空间拷贝到高速缓冲区，完成后置脏并释放缓冲块。
 *
 * Return: 成功返回实际写入的字节数；未写入任何字节或读块失败时返回 -EIO。
 */
int block_write(int dev, long * pos, char * buf, int count)
{
	int block = *pos >> BLOCK_SIZE_BITS;	/* pos 所在文件数据块号 */
	int offset = *pos & (BLOCK_SIZE-1);	/* pos 在数据块中的偏移值 */
	int chars;
	int written = 0;
	struct buffer_head * bh;
	register char * p;			/* 局部寄存器变量，被存放在寄存器中 */

	while (count>0) {			/* 循环写入，直到要写的数据全部写完 */
		chars = BLOCK_SIZE - offset;	/* 本块中还可写入的字节数 */
		if (chars > count)
			chars=count;
		if (chars == BLOCK_SIZE)
			bh = getblk(dev,block);	/* 申请一个整块的高速缓冲块 */
		else
			bh = breada(dev,block,block+1,block+2,-1);	/* 读块并预读后两块 */
		block++;
		if (!bh)
			return written?written:-EIO;
		p = offset + bh->b_data;	/* p 指向本块内开始写入的位置 */
		offset = 0;			/* 下一次写从块首开始 */
		*pos += chars;
		written += chars;		/* 累计写入字节数 */
		count -= chars;
		while (chars-->0)
			*(p++) = get_fs_byte(buf++);
		bh->b_dirt = 1;			/* 置缓冲区已修改（脏）标志 */
		brelse(bh);
	}
	return written;				/* 返回实际写入的字节数 */
}

/**
 * block_read - 从块设备文件的指定偏移处读取数据
 * @dev: 设备号
 * @pos: 设备文件中偏移量指针，读取后更新
 * @buf: 用户空间缓冲区地址
 * @count: 要读取的字节数
 *
 * 与 block_write() 类似，先把 pos 分解为块号和块内偏移，再用 breada() 读入数据块，
 * 并顺带预读后面的两个数据块以提高顺序访问效率，最后把数据从高速缓冲区拷贝到
 * 用户缓冲区并释放缓冲块。
 *
 * Return: 成功返回实际读取的字节数；未读到任何字节或读块失败时返回 -EIO。
 */
int block_read(int dev, unsigned long * pos, char * buf, int count)
{
	int block = *pos >> BLOCK_SIZE_BITS;	/* pos 所在文件数据块号 */
	int offset = *pos & (BLOCK_SIZE-1);	/* pos 在数据块中的偏移值 */
	int chars;
	int read = 0;
	struct buffer_head * bh;
	register char * p;			/* 局部寄存器变量，被存放在寄存器中 */

	while (count>0) {			/* 循环读取，直到要读的数据全部读完 */
		chars = BLOCK_SIZE-offset;	/* 本块中还可读取的字节数 */
		if (chars > count)
			chars = count;
		if (!(bh = breada(dev,block,block+1,block+2,-1)))
			return read?read:-EIO;
		block++;
		p = offset + bh->b_data;	/* p 指向本块内开始读取的位置 */
		offset = 0;			/* 下一次读从块首开始 */
		*pos += chars;
		read += chars;			/* 累计读取字节数 */
		count -= chars;
		while (chars-->0)
			put_fs_byte(*(p++),buf++);
		brelse(bh);
	}
	return read;				/* 返回实际读取的字节数 */
}
