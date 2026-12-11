/*
 *  linux/fs/truncate.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件数据块释放：
 * 本程序用于释放指定 i 节点在设备上占用的所有逻辑块，包括直接块、一次
 * 间接块和二次间接块，从而把文件长度截短为 0，并释放占用的设备空间。
 * 每个 i 节点使用 i_zone[0..6] 共 7 个直接块，i_zone[7] 为一次间接块，
 * i_zone[8] 为二次间接块。
 */

#include <linux/sched.h>	/* 调度程序头文件：定义任务结构、进程 0 数据等 */

#include <sys/stat.h>		/* 文件状态头文件：含有文件或文件系统状态结构 stat{} 和常量 */

/**
 * free_ind - 释放一次间接块及其指向的所有逻辑块
 * @dev: 文件系统所在设备的设备号
 * @block: 一次间接块的逻辑块号
 *
 * block 为 0 时直接返回。否则读入该间接块，逐个释放其中非 0 块号对应的逻辑块，
 * 最后释放该间接块本身（free_block() 见 fs/bitmap.c）。
 */
static void free_ind(int dev,int block)
{
	struct buffer_head * bh;
	unsigned short * p;
	int i;

	if (!block)
		return;
	if (bh=bread(dev,block)) {
		p = (unsigned short *) bh->b_data;	/* 指向块内数据区 */
		for (i=0;i<512;i++,p++)		/* 每个逻辑块上有 512 个块号 */
			if (*p)
				free_block(dev,*p);	/* 释放指定的设备逻辑块 */
		brelse(bh);			/* 释放间接块占用的内存 */
	}
	free_block(dev,block);			/* 最后释放设备上的一次间接块 */
}

/**
 * free_dind - 释放二次间接块及其指向的所有一次间接块
 * @dev: 文件系统所在设备的设备号
 * @block: 二次间接块的逻辑块号
 *
 * block 为 0 时直接返回。否则读入该块，逐个释放其中非 0 项指向的一次间接块
 * （调用 free_ind()），最后释放该二次间接块本身。
 */
static void free_dind(int dev,int block)
{
	struct buffer_head * bh;
	unsigned short * p;
	int i;

	if (!block)
		return;
	if (bh=bread(dev,block)) {
		p = (unsigned short *) bh->b_data;	/* 指向块内数据区 */
		for (i=0;i<512;i++,p++)		/* 每个逻辑块上可连接 512 个二级块 */
			if (*p)
				free_ind(dev,*p);	/* 释放所有一次间接块 */
		brelse(bh);			/* 释放二次间接块占用的内存 */
	}
	free_block(dev,block);			/* 最后释放设备上的二次间接块 */
}

/**
 * truncate - 把文件长度截为 0 并释放占用的逻辑块
 * @inode: 要截断的文件的 i 节点
 *
 * 仅处理常规文件和目录。依次释放 7 个直接块、一次间接块和二次间接块，把 i_zone[]
 * 对应项清 0，最后把 i_size 置 0、置 i_dirt 并更新 i_mtime/i_ctime。
 */
void truncate(struct m_inode * inode)
{
	int i;

	if (!(S_ISREG(inode->i_mode) || S_ISDIR(inode->i_mode)))
		return;
	for (i=0;i<7;i++)
		if (inode->i_zone[i]) {		/* 如果块号不为 0，则释放 */
			free_block(inode->i_dev,inode->i_zone[i]);
			inode->i_zone[i]=0;
		}
	free_ind(inode->i_dev,inode->i_zone[7]);	/* 释放所有一次间接块 */
	free_dind(inode->i_dev,inode->i_zone[8]);	/* 释放所有二次间接块 */
	inode->i_zone[7] = inode->i_zone[8] = 0;	/* 逻辑块项 7、8 置 0 */
	inode->i_size = 0;			/* 文件大小置 0 */
	inode->i_dirt = 1;			/* 置 i 节点已修改标志 */
	inode->i_mtime = inode->i_ctime = CURRENT_TIME;	/* 置修改时间和 i 节点修改时间 */
}

