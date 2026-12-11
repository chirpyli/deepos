/*
 *  linux/fs/bitmap.c
 *
 *  (C) 1991  Linus Torvalds
 */

/* bitmap.c contains the code that handles the inode and block bitmaps */
/*
 * bitmap.c 包含处理 i 节点位图和逻辑块位图的代码。
 *
 * 每个位图由 8 个缓冲块（共 8192 字节、65536 位）组成，第 n 位对应编号为 n
 * 的 i 节点或逻辑块，位为 1 表示该项已被占用。
 */
#include <string.h>

#include <linux/sched.h>
#include <linux/kernel.h>

/* 把 addr 处的一个逻辑块（1024 字节）清零：rep stosl 每次写 4 字节，共 256 次 */
#define clear_block(addr) \
__asm__("cld\n\t" \
	"rep\n\t" \
	"stosl" \
	::"a" (0),"c" (BLOCK_SIZE/4),"D" ((long) (addr)):"cx","di")

/* 把 addr 处位图中的第 nr 位置 1，返回该位原来的值（0 表示原先空闲） */
#define set_bit(nr,addr) ({\
register int res __asm__("ax"); \
__asm__ __volatile__("btsl %2,%3\n\tsetb %%al": \
"=a" (res):"0" (0),"r" (nr),"m" (*(addr))); \
res;})

/* 把 addr 处位图中的第 nr 位清 0，返回该位原来的值（1 表示原先已占用） */
#define clear_bit(nr,addr) ({\
register int res __asm__("ax"); \
__asm__ __volatile__("btrl %2,%3\n\tsetnb %%al": \
"=a" (res):"0" (0),"r" (nr),"m" (*(addr))); \
res;})

/*
 * 在 addr 处共 8192 位的位图中查找第一个为 0 的位，返回位序号（0~8191）；
 * 找不到时返回 8192。每次取 32 位取反，再用 bsf 找出最低位的 1。
 */
#define find_first_zero(addr) ({ \
int __res; \
__asm__("cld\n" \
	"1:\tlodsl\n\t" \
	"notl %%eax\n\t" \
	"bsfl %%eax,%%edx\n\t" \
	"je 2f\n\t" \
	"addl %%edx,%%ecx\n\t" \
	"jmp 3f\n" \
	"2:\taddl $32,%%ecx\n\t" \
	"cmpl $8192,%%ecx\n\t" \
	"jl 1b\n" \
	"3:" \
	:"=c" (__res):"c" (0),"S" (addr):"ax","dx","si"); \
__res;})

/**
 * free_block - 释放设备上的逻辑块
 * @dev: 设备号
 * @block: 要释放的逻辑块号
 *
 * 使该块的缓冲块失效，并把块位图中对应位清 0；最后把位图块置脏，等待写回磁盘。
 * 若块号不在数据区范围内或缓冲块仍被引用，则打印告警并返回。
 */
void free_block(int dev, int block)
{
	struct super_block * sb;
	struct buffer_head * bh;

	if (!(sb = get_super(dev)))
		panic("trying to free block on nonexistent device");
	/* 块号必须位于数据区范围内 */
	if (block < sb->s_firstdatazone || block >= sb->s_nzones)
		panic("trying to free block not in datazone");
	bh = get_hash_table(dev,block);
	if (bh) {
		/* 仍有其他引用（计数不为 1），不能释放 */
		if (bh->b_count != 1) {
			printk("trying to free block (%04x:%d), count=%d\n",
				dev,block,bh->b_count);
			return;
		}
		bh->b_dirt=0;
		bh->b_uptodate=0;
		brelse(bh);
	}
	/* 把块号换算为相对数据区第一个块的位图偏移 */
	block -= sb->s_firstdatazone - 1 ;
	/* 位图中该位原应为 1，若已为 0 说明重复释放 */
	if (clear_bit(block&8191,sb->s_zmap[block/8192]->b_data)) {
		printk("block (%04x:%d) ",dev,block+sb->s_firstdatazone-1);
		panic("free_block: bit already cleared");
	}
	/* 位图块已修改，等待写回 */
	sb->s_zmap[block/8192]->b_dirt = 1;
}

/**
 * new_block - 在设备上申请一个新的逻辑块
 * @dev: 设备号
 *
 * 在块位图中找到第一个空闲位并置 1，换算成实际块号，取得该块的缓冲区并清零。
 *
 * Return: 成功返回新块号，位图已满或超出设备范围时返回 0。
 */
int new_block(int dev)
{
	struct buffer_head * bh;
	struct super_block * sb;
	int i,j;

	if (!(sb = get_super(dev)))
		panic("trying to get new block from nonexistant device");
	j = 8192;
	/* 依次扫描 8 个位图块，查找第一个空闲位 */
	for (i=0 ; i<8 ; i++)
		if (bh=sb->s_zmap[i])
			if ((j=find_first_zero(bh->b_data))<8192)
				break;
	/* 位图已满或没有位图块，申请失败 */
	if (i>=8 || !bh || j>=8192)
		return 0;
	if (set_bit(j,bh->b_data))
		panic("new_block: bit already set");
	bh->b_dirt = 1;
	/* 把位偏移换算为实际逻辑块号 */
	j += i*8192 + sb->s_firstdatazone-1;
	/* 块号超出设备总块数，申请失败 */
	if (j >= sb->s_nzones)
		return 0;
	if (!(bh=getblk(dev,j)))
		panic("new_block: cannot get block");
	if (bh->b_count != 1)
		panic("new block: count is != 1");
	/* 新块清零，并标记为已更新、已修改 */
	clear_block(bh->b_data);
	bh->b_uptodate = 1;
	bh->b_dirt = 1;
	brelse(bh);
	return j;
}

/**
 * free_inode - 释放内存中的 i 节点
 * @inode: 指向要释放的 i 节点；为 NULL 时直接返回
 *
 * 清除 i 节点位图中对应位，并把该 i 节点结构清零。设备号为 0 的 i 节点
 * 从未写回磁盘，直接清零即可。若 i 节点仍被引用或存在硬链接，则无法释放。
 */
void free_inode(struct m_inode * inode)
{
	struct super_block * sb;
	struct buffer_head * bh;

	if (!inode)
		return;
	if (!inode->i_dev) {
		/* 未关联设备的 i 节点，直接清零 */
		memset(inode,0,sizeof(*inode));
		return;
	}
	if (inode->i_count>1) {
		printk("trying to free inode with count=%d\n",inode->i_count);
		panic("free_inode");
	}
	/* 还有硬链接，不能释放 */
	if (inode->i_nlinks)
		panic("trying to free inode with links");
	if (!(sb = get_super(inode->i_dev)))
		panic("trying to free inode on nonexistent device");
	if (inode->i_num < 1 || inode->i_num > sb->s_ninodes)
		panic("trying to free inode 0 or nonexistant inode");
	if (!(bh=sb->s_imap[inode->i_num>>13]))
		panic("nonexistent imap in superblock");
	/* 清除 i 节点位图中的对应位 */
	if (clear_bit(inode->i_num&8191,bh->b_data))
		printk("free_inode: bit already cleared.\n\r");
	/* 位图块已修改；清零内存中的 i 节点结构 */
	bh->b_dirt = 1;
	memset(inode,0,sizeof(*inode));
}

/**
 * new_inode - 在设备上申请一个新的 i 节点
 * @dev: 设备号
 *
 * 先从内存 i 节点表取得一个空闲项，再在 i 节点位图中找到第一个空闲位并置 1，
 * 填写设备号、用户/组 ID 和时间等字段。
 *
 * Return: 成功返回新 i 节点指针，无空闲项或位图已满时返回 NULL。
 */
struct m_inode * new_inode(int dev)
{
	struct m_inode * inode;
	struct super_block * sb;
	struct buffer_head * bh;
	int i,j;

	if (!(inode=get_empty_inode()))
		return NULL;
	if (!(sb = get_super(dev)))
		panic("new_inode with unknown device");
	j = 8192;
	/* 在 8 个 i 节点位图块中查找第一个空闲位 */
	for (i=0 ; i<8 ; i++)
		if (bh=sb->s_imap[i])
			if ((j=find_first_zero(bh->b_data))<8192)
				break;
	/* 位图已满或 i 节点号超出范围，放弃并释放刚取得的 i 节点 */
	if (!bh || j >= 8192 || j+i*8192 > sb->s_ninodes) {
		iput(inode);
		return NULL;
	}
	if (set_bit(j,bh->b_data))
		panic("new_inode: bit already set");
	/* 位图块置脏，填写新 i 节点的基本字段 */
	bh->b_dirt = 1;
	inode->i_count=1;
	inode->i_nlinks=1;
	inode->i_dev=dev;
	inode->i_uid=current->euid;
	inode->i_gid=current->egid;
	inode->i_dirt=1;
	inode->i_num = j + i*8192;
	inode->i_mtime = inode->i_atime = inode->i_ctime = CURRENT_TIME;
	return inode;
}
