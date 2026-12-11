/*
 *  linux/fs/super.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * super.c contains code to handle the super-block tables.
 */
/*
 * 本文件包含处理超级块表的代码。
 *
 * 超级块描述一个文件系统的整体信息：i 节点数、逻辑块数、位图占用的块数、
 * 第一个数据区块号等。内存中的 super_block[NR_SUPER] 数组同时保存最多
 * NR_SUPER 个已安装文件系统的超级块；get_super()/put_super() 负责取得和
 * 释放表项，read_super() 从设备的第 1 块读入超级块并读入两个位图。
 */
#include <linux/config.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/system.h>

#include <errno.h>
#include <sys/stat.h>

int sync_dev(int dev);
void wait_for_keypress(void);

/* set_bit uses setb, as gas doesn't recognize setc */
/* set_bit 用 bt 指令测试位并用 setb 取出原来的位值，因为 gas 不识别 setc 助记符 */
#define set_bit(bitnr,addr) ({ \
register int __res __asm__("ax"); \
__asm__("bt %2,%3;setb %%al":"=a" (__res):"a" (0),"r" (bitnr),"m" (*(addr))); \
__res; })

/* 内存超级块表，每个已安装的文件系统占一项 */
struct super_block super_block[NR_SUPER];
/* this is initialized in init/main.c */
/* 根文件系统所在设备号，在 init/main.c 中初始化 */
int ROOT_DEV = 0;

/**
 * lock_super - 锁定超级块
 * @sb: 要锁定的超级块
 *
 * 关中断后等待 s_lock 清 0，醒来后置位 s_lock，防止其他进程同时操作该超级块。
 */
static void lock_super(struct super_block * sb)
{
	cli();
	while (sb->s_lock)
		sleep_on(&(sb->s_wait));
	sb->s_lock = 1;
	sti();
}

/**
 * free_super - 解除超级块锁定
 * @sb: 要解锁的超级块
 *
 * 清除 s_lock 并唤醒在 s_wait 上等待的进程。
 */
static void free_super(struct super_block * sb)
{
	cli();
	sb->s_lock = 0;
	wake_up(&(sb->s_wait));
	sti();
}

/**
 * wait_on_super - 等待超级块解锁但不加锁
 * @sb: 要等待的超级块
 *
 * 关中断后在 s_wait 上睡眠直到 s_lock 为 0，但不置位锁。
 */
static void wait_on_super(struct super_block * sb)
{
	cli();
	while (sb->s_lock)
		sleep_on(&(sb->s_wait));
	sti();
}

/**
 * get_super - 取得设备对应的超级块
 * @dev: 设备号
 *
 * 在 super_block[] 中按 s_dev 查找。等待解锁期间表项可能被释放，醒来后重新
 * 核对设备号，不符则从头查找。
 *
 * Return: 找到返回超级块指针；dev 为 0 或表中无对应项时返回 NULL。
 */
struct super_block * get_super(int dev)
{
	struct super_block * s;

	if (!dev)
		return NULL;
	s = 0+super_block;
	while (s < NR_SUPER+super_block)
		if (s->s_dev == dev) {
			wait_on_super(s);
			/* 醒来后重新确认，防止表项在等待期间被释放 */
			if (s->s_dev == dev)
				return s;
			s = 0+super_block;
		} else
			s++;
	return NULL;
}

/**
 * put_super - 释放设备的超级块表项
 * @dev: 设备号
 *
 * 把 s_dev 清 0，并释放 i 节点位图和逻辑块位图占用的所有缓冲块。根设备或
 * 仍被安装（s_imount 非空）的文件系统不允许释放。
 */
void put_super(int dev)
{
	struct super_block * sb;
	struct m_inode * inode;
	int i;

	/* 根文件系统不能被释放 */
	if (dev == ROOT_DEV) {
		printk("root diskette changed: prepare for armageddon\n\r");
		return;
	}
	if (!(sb = get_super(dev)))
		return;
	/* 仍被安装（有安装点）的文件系统不能释放 */
	if (sb->s_imount) {
		printk("Mounted disk changed - tssk, tssk\n\r");
		return;
	}
	lock_super(sb);
	sb->s_dev = 0;
	/* 释放 i 节点位图和逻辑块位图占用的所有缓冲块 */
	for(i=0;i<I_MAP_SLOTS;i++)
		brelse(sb->s_imap[i]);
	for(i=0;i<Z_MAP_SLOTS;i++)
		brelse(sb->s_zmap[i]);
	free_super(sb);
	return;
}

/**
 * read_super - 从设备读入超级块
 * @dev: 设备号
 *
 * 先检查软盘是否更换；若超级块已在内存中则直接返回。否则分配空表项，从设备
 * 第 1 块读入 d_super_block，校验魔数 SUPER_MAGIC，再依次读入 i 节点位图和
 * 逻辑块位图，并把第 0 位（0 号 i 节点/逻辑块）预置位。
 *
 * Return: 成功返回内存超级块指针；dev 为 0、读入失败、魔数不符或表满时返回 NULL。
 */
static struct super_block * read_super(int dev)
{
	struct super_block * s;
	struct buffer_head * bh;
	int i,block;

	if (!dev)
		return NULL;
	/* 检查软盘是否被更换，若已更换则作废旧缓存 */
	check_disk_change(dev);
	/* 超级块已在内存表中，直接返回 */
	if (s = get_super(dev))
		return s;
	/* 在表中找一个空表项 */
	for (s = 0+super_block ;; s++) {
		if (s >= NR_SUPER+super_block)
			return NULL;
		if (!s->s_dev)
			break;
	}
	s->s_dev = dev;
	s->s_isup = NULL;
	s->s_imount = NULL;
	s->s_time = 0;
	s->s_rd_only = 0;
	s->s_dirt = 0;
	lock_super(s);
	/* 读设备第 1 块，即超级块所在块 */
	if (!(bh = bread(dev,1))) {
		s->s_dev=0;
		free_super(s);
		return NULL;
	}
	/* 把磁盘超级块结构复制到内存超级块中 */
	*((struct d_super_block *) s) =
		*((struct d_super_block *) bh->b_data);
	brelse(bh);
	/* 魔数不符，说明不是有效的 Linux 文件系统 */
	if (s->s_magic != SUPER_MAGIC) {
		s->s_dev = 0;
		free_super(s);
		return NULL;
	}
	/* 清空位图缓冲块指针 */
	for (i=0;i<I_MAP_SLOTS;i++)
		s->s_imap[i] = NULL;
	for (i=0;i<Z_MAP_SLOTS;i++)
		s->s_zmap[i] = NULL;
	block=2;
	/* 从第 2 块开始依次读入 i 节点位图块 */
	for (i=0 ; i < s->s_imap_blocks ; i++)
		if (s->s_imap[i]=bread(dev,block))
			block++;
		else
			break;
	/* 再读入逻辑块位图块 */
	for (i=0 ; i < s->s_zmap_blocks ; i++)
		if (s->s_zmap[i]=bread(dev,block))
			block++;
		else
			break;
	/* 位图块数不符，释放已读入的缓冲块并返回 */
	if (block != 2+s->s_imap_blocks+s->s_zmap_blocks) {
		for(i=0;i<I_MAP_SLOTS;i++)
			brelse(s->s_imap[i]);
		for(i=0;i<Z_MAP_SLOTS;i++)
			brelse(s->s_zmap[i]);
		s->s_dev=0;
		free_super(s);
		return NULL;
	}
	/* 位图第 0 位对应的 0 号 i 节点/逻辑块保留不用，预先置位 */
	s->s_imap[0]->b_data[0] |= 1;
	s->s_zmap[0]->b_data[0] |= 1;
	free_super(s);
	return s;
}

/**
 * sys_umount - 卸载文件系统
 * @dev_name: 块设备文件路径名
 *
 * 由设备文件名取设备号，确认是块设备、非根设备且已安装，并确保该设备上没有
 * 仍被引用的 i 节点；然后清除安装点标志，释放安装点、根 i 节点和超级块，最后同步设备。
 *
 * Return: 成功返回 0；找不到设备返回 -ENOENT，非块设备返回 -ENOTBLK，
 * 根设备或设备忙返回 -EBUSY。
 */
int sys_umount(char * dev_name)
{
	struct m_inode * inode;
	struct super_block * sb;
	int dev;

	/* 由设备文件名取得 i 节点，其 i_zone[0] 保存设备号 */
	if (!(inode=namei(dev_name)))
		return -ENOENT;
	dev = inode->i_zone[0];
	/* 不是块设备，不能作为文件系统卸载 */
	if (!S_ISBLK(inode->i_mode)) {
		iput(inode);
		return -ENOTBLK;
	}
	iput(inode);
	/* 根文件系统不能卸载 */
	if (dev==ROOT_DEV)
		return -EBUSY;
	/* 未找到超级块，或该设备并未被安装 */
	if (!(sb=get_super(dev)) || !(sb->s_imount))
		return -ENOENT;
	/* 安装点 i 节点的 i_mount 应为 1 */
	if (!sb->s_imount->i_mount)
		printk("Mounted inode has i_mount=0\n");
	/* 该设备上还有 i 节点被引用，说明设备仍然忙 */
	for (inode=inode_table+0 ; inode<inode_table+NR_INODE ; inode++)
		if (inode->i_dev==dev && inode->i_count)
				return -EBUSY;
	/* 清除安装点标志，释放相关 i 节点和超级块，最后同步设备 */
	sb->s_imount->i_mount=0;
	iput(sb->s_imount);
	sb->s_imount = NULL;
	iput(sb->s_isup);
	sb->s_isup = NULL;
	put_super(dev);
	sync_dev(dev);
	return 0;
}

/**
 * sys_mount - 安装文件系统
 * @dev_name: 块设备文件路径名
 * @dir_name: 安装点目录路径名
 * @rw_flag: 保留未用
 *
 * 取得设备号并读入其超级块，确认安装点未被使用且不是根目录，然后让超级块的
 * s_imount 指向安装点 i 节点，并把安装点的 i_mount 置 1。
 *
 * Return: 成功返回 0；路径无效返回 -ENOENT，设备类型或安装点不合要求返回 -EPERM，
 * 超级块不存在或设备/目录已安装返回 -EBUSY。
 */
int sys_mount(char * dev_name, char * dir_name, int rw_flag)
{
	struct m_inode * dev_i, * dir_i;
	struct super_block * sb;
	int dev;

	/* 取得设备 i 节点，其 i_zone[0] 保存块设备号 */
	if (!(dev_i=namei(dev_name)))
		return -ENOENT;
	dev = dev_i->i_zone[0];
	if (!S_ISBLK(dev_i->i_mode)) {
		iput(dev_i);
		return -EPERM;
	}
	iput(dev_i);
	if (!(dir_i=namei(dir_name)))
		return -ENOENT;
	/* 安装点必须是目录，不能被其他进程使用，也不能是根目录 */
	if (dir_i->i_count != 1 || dir_i->i_num == ROOT_INO) {
		iput(dir_i);
		return -EBUSY;
	}
	if (!S_ISDIR(dir_i->i_mode)) {
		iput(dir_i);
		return -EPERM;
	}
	/* 读入设备超级块 */
	if (!(sb=read_super(dev))) {
		iput(dir_i);
		return -EBUSY;
	}
	/* 该设备已经安装过 */
	if (sb->s_imount) {
		iput(dir_i);
		return -EBUSY;
	}
	/* 该目录已经是一个安装点 */
	if (dir_i->i_mount) {
		iput(dir_i);
		return -EPERM;
	}
	/* 建立安装关系；此处不 iput(dir_i)，留到 umount 时释放 */
	sb->s_imount=dir_i;
	dir_i->i_mount=1;
	dir_i->i_dirt=1;		/* NOTE! we don't iput(dir_i) */
	return 0;			/* we do that in umount */
}

/**
 * mount_root - 安装根文件系统
 *
 * 由 init/main.c 在系统初始化时调用：初始化文件表和超级块表，读入根设备的
 * 超级块与根 i 节点，让当前进程的 pwd/root 指向根目录，最后统计并打印空闲
 * 逻辑块和空闲 i 节点数。
 */
void mount_root(void)
{
	int i,free;
	struct super_block * p;
	struct m_inode * mi;

	/* 磁盘 i 节点结构必须为 32 字节 */
	if (32 != sizeof (struct d_inode))
		panic("bad i-node size");
	/* 初始化文件表 */
	for(i=0;i<NR_FILE;i++)
		file_table[i].f_count=0;
	/* 若根设备是软盘，提示插入根盘 */
	if (MAJOR(ROOT_DEV) == 2) {
		printk("Insert root floppy and press ENTER");
		wait_for_keypress();
	}
	/* 清空超级块表 */
	for(p = &super_block[0] ; p < &super_block[NR_SUPER] ; p++) {
		p->s_dev = 0;
		p->s_lock = 0;
		p->s_wait = NULL;
	}
	/* 读入根设备超级块和根 i 节点 */
	if (!(p=read_super(ROOT_DEV)))
		panic("Unable to mount root");
	if (!(mi=iget(ROOT_DEV,ROOT_INO)))
		panic("Unable to read root i-node");
	/* 根 i 节点被 pwd、root、s_isup、s_imount 四处引用，故计数加 3 */
	mi->i_count += 3 ;	/* NOTE! it is logically used 4 times, not 1 */
	p->s_isup = p->s_imount = mi;
	current->pwd = mi;
	current->root = mi;
	/* 统计空闲逻辑块：置位并检查原值，原值为 0 表示空闲 */
	free=0;
	i=p->s_nzones;
	while (-- i >= 0)
		if (!set_bit(i&8191,p->s_zmap[i>>13]->b_data))
			free++;
	printk("%d/%d free blocks\n\r",free,p->s_nzones);
	/* 统计空闲 i 节点，i 节点号从 1 开始 */
	free=0;
	i=p->s_ninodes+1;
	while (-- i >= 0)
		if (!set_bit(i&8191,p->s_imap[i>>13]->b_data))
			free++;
	printk("%d/%d free inodes\n\r",free,p->s_ninodes);
}
