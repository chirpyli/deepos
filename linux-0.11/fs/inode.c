/*
 *  linux/fs/inode.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * inode.c 包含 i 节点的分配、释放、读写和同步函数。
 *
 * 内存中维护一个 i 节点表 inode_table[NR_INODE]，每个表项对应一个正在
 * 使用的 i 节点。iget()/iput() 分别取得和释放 i 节点；read_inode()/
 * write_inode() 在内存 i 节点与磁盘上的 d_inode 之间复制数据。i_count
 * 记录引用次数，i_dirt 表示内容已被修改、需要写回磁盘，i_lock 用于保证
 * 同一时刻只有一个进程读/写该 i 节点。
 */

#include <string.h>
#include <sys/stat.h>

#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <asm/system.h>

/* 内存 i 节点表，系统同时最多使用 NR_INODE 个 i 节点 */
struct m_inode inode_table[NR_INODE]={{0,},};

/* 磁盘 i 节点读/写函数，在本文件后半部分实现 */
static void read_inode(struct m_inode * inode);
static void write_inode(struct m_inode * inode);

/**
 * wait_on_inode - 等待 i 节点解锁
 * @inode: 要等待的 i 节点
 *
 * 关中断后在 i_wait 上睡眠直到 i_lock 为 0，但不置位锁。
 */
static inline void wait_on_inode(struct m_inode * inode)
{
	cli();
	while (inode->i_lock)
		sleep_on(&inode->i_wait);
	sti();
}

/**
 * lock_inode - 锁定 i 节点
 * @inode: 要锁定的 i 节点
 *
 * 关中断后等待 i_lock 清 0，醒来后置位 i_lock。
 */
static inline void lock_inode(struct m_inode * inode)
{
	cli();
	while (inode->i_lock)
		sleep_on(&inode->i_wait);
	inode->i_lock=1;
	sti();
}

/**
 * unlock_inode - 解除 i 节点锁定
 * @inode: 要解锁的 i 节点
 *
 * 清除 i_lock 并唤醒在 i_wait 上等待的进程。
 */
static inline void unlock_inode(struct m_inode * inode)
{
	inode->i_lock=0;
	wake_up(&inode->i_wait);
}

/**
 * invalidate_inodes - 使设备上的所有 i 节点失效
 * @dev: 设备号
 *
 * 遍历 inode_table[]，等待每个 i 节点解锁后清除其 i_dev 和 i_dirt。设备被更换
 * 或卸载时调用；若仍有 i 节点被引用则打印警告。
 */
void invalidate_inodes(int dev)
{
	int i;
	struct m_inode * inode;

	inode = 0+inode_table;
	for(i=0 ; i<NR_INODE ; i++,inode++) {
		wait_on_inode(inode);
		if (inode->i_dev == dev) {
			/* 仍有进程在使用该 i 节点，提示异常 */
			if (inode->i_count)
				printk("inode in use on removed disk\n\r");
			inode->i_dev = inode->i_dirt = 0;
		}
	}
}

/**
 * sync_inodes - 把所有脏 i 节点写回磁盘
 *
 * 遍历 inode_table[]，等待解锁后把 i_dirt 置位且非管道的 i 节点写回磁盘。
 * 管道 i 节点的数据在内存页面中，没有对应的磁盘 i 节点，因此跳过。
 */
void sync_inodes(void)
{
	int i;
	struct m_inode * inode;

	inode = 0+inode_table;
	for(i=0 ; i<NR_INODE ; i++,inode++) {
		wait_on_inode(inode);
		if (inode->i_dirt && !inode->i_pipe)
			write_inode(inode);
	}
}

/**
 * _bmap - 把文件内逻辑块号映射为设备上的物理块号
 * @inode: 文件 i 节点
 * @block: 文件内逻辑块号
 * @create: 非 0 时允许在必要时分配新块
 *
 * i_zone[0..6] 为 7 个直接块；i_zone[7] 指向含 512 个块号的一次间接块；
 * i_zone[8] 指向二次间接块（512 个一次间接块）。因此一个文件最大为
 * 7+512+512*512 块。分配新块时会更新 i_ctime 和 i_dirt。
 *
 * Return: 成功返回物理块号；该逻辑块未分配或分配失败时返回 0。
 */
static int _bmap(struct m_inode * inode,int block,int create)
{
	struct buffer_head * bh;
	int i;

	/* 逻辑块号必须落在文件系统支持的范围内 */
	if (block<0)
		panic("_bmap: block<0");
	if (block >= 7+512+512*512)
		panic("_bmap: block>big");
	/* 直接块：i_zone[0..6] 直接指向数据块 */
	if (block<7) {
		/* 需要时分配新块，并更新修改时间和脏标志 */
		if (create && !inode->i_zone[block])
			if (inode->i_zone[block]=new_block(inode->i_dev)) {
				inode->i_ctime=CURRENT_TIME;
				inode->i_dirt=1;
			}
		return inode->i_zone[block];
	}
	block -= 7;
	/* 一次间接块：i_zone[7] 指向含 512 个块号的间接块 */
	if (block<512) {
		/* 若还没有间接块且需要创建，先分配该间接块 */
		if (create && !inode->i_zone[7])
			if (inode->i_zone[7]=new_block(inode->i_dev)) {
				inode->i_dirt=1;
				inode->i_ctime=CURRENT_TIME;
			}
		if (!inode->i_zone[7])
			return 0;
		if (!(bh = bread(inode->i_dev,inode->i_zone[7])))
			return 0;
		/* 从间接块中取出第 block 个块号 */
		i = ((unsigned short *) (bh->b_data))[block];
		/* 需要时分配数据块，并把新块号写入间接块 */
		if (create && !i)
			if (i=new_block(inode->i_dev)) {
				((unsigned short *) (bh->b_data))[block]=i;
				bh->b_dirt=1;
			}
		brelse(bh);
		return i;
	}
	block -= 512;
	/* 二次间接块：i_zone[8] 指向第一层索引块，其中每项又指向一个间接块 */
	if (create && !inode->i_zone[8])
		if (inode->i_zone[8]=new_block(inode->i_dev)) {
			inode->i_dirt=1;
			inode->i_ctime=CURRENT_TIME;
		}
	if (!inode->i_zone[8])
		return 0;
	if (!(bh=bread(inode->i_dev,inode->i_zone[8])))
		return 0;
	/* block>>9 选第一层索引项 */
	i = ((unsigned short *)bh->b_data)[block>>9];
	if (create && !i)
		if (i=new_block(inode->i_dev)) {
			((unsigned short *) (bh->b_data))[block>>9]=i;
			bh->b_dirt=1;
		}
	brelse(bh);
	if (!i)
		return 0;
	if (!(bh=bread(inode->i_dev,i)))
		return 0;
	/* block&511 选第二层间接块中的槽位 */
	i = ((unsigned short *)bh->b_data)[block&511];
	if (create && !i)
		if (i=new_block(inode->i_dev)) {
			((unsigned short *) (bh->b_data))[block&511]=i;
			bh->b_dirt=1;
		}
	brelse(bh);
	return i;
}

/**
 * bmap - 取得文件逻辑块对应的物理块号
 * @inode: 文件 i 节点
 * @block: 文件内逻辑块号
 *
 * 调用 _bmap() 且 create=0，不分配新块。
 *
 * Return: 返回物理块号；该逻辑块尚未分配时返回 0。
 */
int bmap(struct m_inode * inode,int block)
{
	return _bmap(inode,block,0);
}

/**
 * create_block - 取得文件逻辑块号，必要时分配新块
 * @inode: 文件 i 节点
 * @block: 文件内逻辑块号
 *
 * 调用 _bmap() 且 create=1，若该逻辑块尚未分配则从设备上申请新块。
 *
 * Return: 成功返回物理块号；分配失败时返回 0。
 */
int create_block(struct m_inode * inode, int block)
{
	return _bmap(inode,block,1);
}
		
/**
 * iput - 释放对 i 节点的一次引用
 * @inode: 要释放引用的 i 节点；为 NULL 时直接返回
 *
 * 引用计数降为 0 时：管道 i 节点归还其内存页面；无设备号的 i 节点仅递减计数；
 * 块设备 i 节点先同步设备；硬链接数为 0 时截断文件并释放磁盘 i 节点；否则若
 * 内容已脏则写回磁盘后再次检查。
 */
void iput(struct m_inode * inode)
{
	if (!inode)
		return;
	wait_on_inode(inode);
	if (!inode->i_count)
		panic("iput: trying to free free inode");
	if (inode->i_pipe) {
		wake_up(&inode->i_wait);
		if (--inode->i_count)
			return;
		/* 管道数据在内存页中，最后一个引用释放时归还页面 */
		free_page(inode->i_size);
		inode->i_count=0;
		inode->i_dirt=0;
		inode->i_pipe=0;
		return;
	}
	if (!inode->i_dev) {
		/* 未关联设备的 i 节点，仅递减计数 */
		inode->i_count--;
		return;
	}
	if (S_ISBLK(inode->i_mode)) {
		/* 块设备 i 节点：先同步该设备上的数据 */
		sync_dev(inode->i_zone[0]);
		wait_on_inode(inode);
	}
repeat:
	if (inode->i_count>1) {
		inode->i_count--;
		return;
	}
	if (!inode->i_nlinks) {
		/* 没有硬链接：截断文件并释放磁盘 i 节点 */
		truncate(inode);
		free_inode(inode);
		return;
	}
	if (inode->i_dirt) {
		write_inode(inode);	/* we can sleep - so do again */
		wait_on_inode(inode);
		goto repeat;
	}
	inode->i_count--;
	return;
}

/**
 * get_empty_inode - 从内存 i 节点表中取得一个空闲 i 节点
 *
 * 从上次扫描位置 last_inode 之后循环查找，优先选择既未弄脏也未锁定的表项。
 * 取得后等待解锁并写回脏数据，然后清零并置 i_count 为 1。
 *
 * Return: 返回空闲 i 节点指针；表中没有空闲项时打印 i 节点表并 panic。
 */
struct m_inode * get_empty_inode(void)
{
	struct m_inode * inode;
	static struct m_inode * last_inode = inode_table;
	int i;

	do {
		inode = NULL;
		/* 从 last_inode 之后开始循环扫描，使各表项使用均衡 */
		for (i = NR_INODE; i ; i--) {
			if (++last_inode >= inode_table + NR_INODE)
				last_inode = inode_table;
			if (!last_inode->i_count) {
				inode = last_inode;
				if (!inode->i_dirt && !inode->i_lock)
					break;
			}
		}
		if (!inode) {
			/* 没有空闲 i 节点，打印 i 节点表并进入 panic */
			for (i=0 ; i<NR_INODE ; i++)
				printk("%04x: %6d\t",inode_table[i].i_dev,
					inode_table[i].i_num);
			panic("No free inodes in mem");
		}
		wait_on_inode(inode);
		/* 若选中项已脏则写回；等待期间可能被其他进程占用，故循环检查 */
		while (inode->i_dirt) {
			write_inode(inode);
			wait_on_inode(inode);
		}
	} while (inode->i_count);
	memset(inode,0,sizeof(*inode));
	inode->i_count = 1;
	return inode;
}

/**
 * get_pipe_inode - 取得一个用于管道的 i 节点
 *
 * 先取得空闲 i 节点，再为其申请一页内存作为环形管道缓冲区（地址保存在 i_size），
 * 读写指针清 0，并把 i_count 置 2 表示读、写两端各占一个引用。
 *
 * Return: 成功返回管道 i 节点指针；无空闲 i 节点或申请内存页失败时返回 NULL。
 */
struct m_inode * get_pipe_inode(void)
{
	struct m_inode * inode;

	if (!(inode = get_empty_inode()))
		return NULL;
	/* 申请的页面地址保存在 i_size 中，用作管道缓冲区 */
	if (!(inode->i_size=get_free_page())) {
		inode->i_count = 0;
		return NULL;
	}
	inode->i_count = 2;	/* sum of readers/writers */
	/* 管道初始为空，读写指针都指向 0 */
	PIPE_HEAD(*inode) = PIPE_TAIL(*inode) = 0;
	inode->i_pipe = 1;
	return inode;
}

/**
 * iget - 取得设备上的指定 i 节点
 * @dev: 设备号
 * @nr: i 节点号
 *
 * 若该 i 节点已在内存表中则增加引用计数后返回；若是安装点则改为返回被安装
 * 文件系统的根 i 节点。若不在表中，则使用预先取得的空闲 i 节点，设置设备号
 * 和编号后从磁盘读入。
 *
 * Return: 成功返回 i 节点指针；无可用空闲 i 节点时返回 NULL。
 */
struct m_inode * iget(int dev,int nr)
{
	struct m_inode * inode, * empty;

	if (!dev)
		panic("iget with dev==0");
	/* 先取得一个备用空闲 i 节点，供从磁盘读入时使用 */
	empty = get_empty_inode();
	inode = inode_table;
	while (inode < NR_INODE+inode_table) {
		if (inode->i_dev != dev || inode->i_num != nr) {
			inode++;
			continue;
		}
		wait_on_inode(inode);
		/* 睡眠后重新核对，防止表项在等待期间被改动 */
		if (inode->i_dev != dev || inode->i_num != nr) {
			inode = inode_table;
			continue;
		}
		inode->i_count++;
		if (inode->i_mount) {
			int i;

			/* 该 i 节点是安装点：找到对应超级块，转到其根 i 节点 */
			for (i = 0 ; i<NR_SUPER ; i++)
				if (super_block[i].s_imount==inode)
					break;
			if (i >= NR_SUPER) {
				printk("Mounted inode hasn't got sb\n");
				if (empty)
					iput(empty);
				return inode;
			}
			iput(inode);
			dev = super_block[i].s_dev;
			nr = ROOT_INO;
			inode = inode_table;
			continue;
		}
		if (empty)
			iput(empty);
		return inode;
	}
	if (!empty)
		return (NULL);
	/* 表中没有：使用备用 i 节点，设置设备号和编号后从磁盘读入 */
	inode=empty;
	inode->i_dev = dev;
	inode->i_num = nr;
	read_inode(inode);
	return inode;
}

/**
 * read_inode - 从磁盘读入 i 节点
 * @inode: 内存 i 节点，其 i_dev/i_num 已设置
 *
 * 计算 i 节点所在逻辑块（引导块、超级块之后依次是 i 节点位图和逻辑块位图，
 * 再往后是 i 节点区），把磁盘 d_inode 结构复制到内存 i 节点中。函数内部会
 * 锁定并在结束时解锁该 i 节点。
 */
static void read_inode(struct m_inode * inode)
{
	struct super_block * sb;
	struct buffer_head * bh;
	int block;

	lock_inode(inode);
	if (!(sb=get_super(inode->i_dev)))
		panic("trying to read inode without dev");
	/* 第 2 块起依次是位图区和 i 节点区 */
	block = 2 + sb->s_imap_blocks + sb->s_zmap_blocks +
		(inode->i_num-1)/INODES_PER_BLOCK;
	if (!(bh=bread(inode->i_dev,block)))
		panic("unable to read i-node block");
	/* 取块内第 (i_num-1)%INODES_PER_BLOCK 个磁盘 i 节点 */
	*(struct d_inode *)inode =
		((struct d_inode *)bh->b_data)
			[(inode->i_num-1)%INODES_PER_BLOCK];
	brelse(bh);
	unlock_inode(inode);
}

/**
 * write_inode - 把内存 i 节点写回磁盘
 * @inode: 要写回的 i 节点
 *
 * 仅当 i_dirt 置位且 i_dev 有效时处理：计算所在逻辑块，读出该块，把内存 i 节点
 * 复制到对应槽位，置缓冲区脏并清除 i_dirt。函数内部会锁定并在结束时解锁。
 */
static void write_inode(struct m_inode * inode)
{
	struct super_block * sb;
	struct buffer_head * bh;
	int block;

	lock_inode(inode);
	/* 无需写回：内容未修改或没有设备号 */
	if (!inode->i_dirt || !inode->i_dev) {
		unlock_inode(inode);
		return;
	}
	if (!(sb=get_super(inode->i_dev)))
		panic("trying to write inode without device");
	block = 2 + sb->s_imap_blocks + sb->s_zmap_blocks +
		(inode->i_num-1)/INODES_PER_BLOCK;
	if (!(bh=bread(inode->i_dev,block)))
		panic("unable to read i-node block");
	((struct d_inode *)bh->b_data)
		[(inode->i_num-1)%INODES_PER_BLOCK] =
			*(struct d_inode *)inode;
	/* 置缓冲区脏，并清除 i 节点的脏标志 */
	bh->b_dirt=1;
	inode->i_dirt=0;
	brelse(bh);
	unlock_inode(inode);
}
