/*
 *  linux/fs/buffer.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *  'buffer.c' implements the buffer-cache functions. Race-conditions have
 * been avoided by NEVER letting a interrupt change a buffer (except for the
 * data, of course), but instead letting the caller do it. NOTE! As interrupts
 * can wake up a caller, some cli-sti sequences are needed to check for
 * sleep-on-calls. These should be extremely quick, though (I hope).
 */

/*
 * NOTE! There is one discordant note here: checking floppies for
 * disk change. This is where it fits best, I think, as it should
 * invalidate changed floppy-disk-caches.
 */

/*
 * 本文件实现高速缓冲（buffer cache）的管理。缓冲区位于内核代码末端 end
 * 与主内存区之间，是内存与块设备之间的中间层：除块设备驱动外，内核其他
 * 部分要访问磁盘数据都要经过缓冲区。
 *
 * 每个缓冲区为 1KB，与磁盘逻辑块大小相同，由 buffer_head 结构描述并保存
 * 对应块的状态。缓冲区按 (设备号^逻辑块号)%NR_HASH 挂入哈希表以便快速查找；
 * 同时所有缓冲区头通过 b_prev_free/b_next_free 组成双向环形空闲链表
 * free_list，实际上是一个最近最少使用（LRU）表。
 *
 * 为避免竞态，中断处理程序从不修改缓冲区头（当然数据本身除外），而只由
 * 调用者修改。因为中断可能唤醒等待的调用者，检查睡眠条件时要用 cli/sti
 * 组成很短的临界区。
 */

#include <stdarg.h>
 
#include <linux/config.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/system.h>
#include <asm/io.h>

extern int end;
/* 缓冲区头数组的起始地址，紧接在内核数据段末尾 end 之后 */
struct buffer_head * start_buffer = (struct buffer_head *) &end;
/* 缓冲区哈希表，以 (设备号^逻辑块号)%NR_HASH 为下标 */
struct buffer_head * hash_table[NR_HASH];
/* 空闲（LRU）缓冲块双向链表的头指针 */
static struct buffer_head * free_list;
/* 没有空闲缓冲区时，等待的进程在这个等待队列上睡眠 */
static struct task_struct * buffer_wait = NULL;
/* 实际划分出的缓冲区块数 */
int NR_BUFFERS = 0;

/**
 * wait_on_buffer - 等待缓冲块解锁
 * @bh: 要等待的 buffer_head
 *
 * 若 b_lock 置位（正在进行块设备 I/O），则在 b_wait 队列上睡眠。关中断保证
 * 检查条件与进入睡眠的原子性。
 */
static inline void wait_on_buffer(struct buffer_head * bh)
{
	cli();
	while (bh->b_lock)
		sleep_on(&bh->b_wait);
	sti();
}

/**
 * sys_sync - 同步全部脏 i 节点和缓冲块到设备
 *
 * 先把内存中已修改的 i 节点写回其对应的缓冲块，再遍历所有缓冲区，等待解锁后
 * 把脏缓冲块写回块设备。由 sync 系统调用使用。
 *
 * Return: 始终返回 0。
 */
int sys_sync(void)
{
	int i;
	struct buffer_head * bh;

	/* 刷新所有脏 i 节点，其内容会写入相应的缓冲块 */
	sync_inodes();		/* write out inodes into buffers */
	/* 遍历全部缓冲区，等待其解锁后把脏块写回设备 */
	bh = start_buffer;
	for (i=0 ; i<NR_BUFFERS ; i++,bh++) {
		wait_on_buffer(bh);
		if (bh->b_dirt)
			ll_rw_block(WRITE,bh);
	}
	return 0;
}

/**
 * sync_dev - 同步指定设备上的数据
 * @dev: 设备号
 *
 * 分两遍扫描缓冲区：第一遍写回该设备的脏块；然后同步 i 节点（可能又弄脏某些
 * 缓冲块），第二遍再写回这些块，从而保证设备上的数据和元数据保持一致。
 *
 * Return: 始终返回 0。
 */
int sync_dev(int dev)
{
	int i;
	struct buffer_head * bh;

	/* 第一遍：写回该设备的脏缓冲块 */
	bh = start_buffer;
	for (i=0 ; i<NR_BUFFERS ; i++,bh++) {
		if (bh->b_dev != dev)
			continue;
		wait_on_buffer(bh);
		/* 睡眠期间设备号可能改变，故醒来后重新确认 */
		if (bh->b_dev == dev && bh->b_dirt)
			ll_rw_block(WRITE,bh);
	}
	sync_inodes();
	/* 第二遍：i 节点写回后可能又产生脏块，再写回一次 */
	bh = start_buffer;
	for (i=0 ; i<NR_BUFFERS ; i++,bh++) {
		if (bh->b_dev != dev)
			continue;
		wait_on_buffer(bh);
		if (bh->b_dev == dev && bh->b_dirt)
			ll_rw_block(WRITE,bh);
	}
	return 0;
}

/**
 * invalidate_buffers - 使设备上的所有缓冲块失效
 * @dev: 设备号
 *
 * 等待该设备的每个缓冲块解锁后清除 b_uptodate 和 b_dirt。磁盘被更换或文件系统
 * 被卸载时调用，避免继续使用旧盘的数据。
 */
void inline invalidate_buffers(int dev)
{
	int i;
	struct buffer_head * bh;

	bh = start_buffer;
	for (i=0 ; i<NR_BUFFERS ; i++,bh++) {
		if (bh->b_dev != dev)
			continue;
		wait_on_buffer(bh);
		/* 睡眠后再次确认设备号，防止该缓冲块已被移作他用 */
		if (bh->b_dev == dev)
			bh->b_uptodate = bh->b_dirt = 0;
	}
}

/*
 * This routine checks whether a floppy has been changed, and
 * invalidates all buffer-cache-entries in that case. This
 * is a relatively slow routine, so we have to try to minimize using
 * it. Thus it is called only upon a 'mount' or 'open'. This
 * is the best way of combining speed and utility, I think.
 * People changing diskettes in the middle of an operation deserve
 * to loose :-)
 *
 * NOTE! Although currently this is only for floppies, the idea is
 * that any additional removable block-device will use this routine,
 * and that mount/open needn't know that floppies/whatever are
 * special.
 */
/**
 * check_disk_change - 检查可移动设备（软盘）是否已被更换
 * @dev: 设备号
 *
 * 目前只处理软盘（主设备号 2）：未更换则直接返回；已更换则释放其超级块，并作废
 * 该设备上的所有 i 节点和缓冲块缓存。该操作较慢，故只在 mount/open 时调用。
 */
void check_disk_change(int dev)
{
	int i;

	/* 不是软盘设备，直接返回 */
	if (MAJOR(dev) != 2)
		return;
	/* 软盘未更换，无需处理 */
	if (!floppy_change(dev & 0x03))
		return;
	/* 设备已更换：释放其超级块，并作废其 i 节点和缓冲块 */
	for (i=0 ; i<NR_SUPER ; i++)
		if (super_block[i].s_dev == dev)
			put_super(super_block[i].s_dev);
	invalidate_inodes(dev);
	invalidate_buffers(dev);
}

/* 哈希函数：设备号与逻辑块号异或后对 NR_HASH 取模，得到哈希表下标 */
#define _hashfn(dev,block) (((unsigned)(dev^block))%NR_HASH)
#define hash(dev,block) hash_table[_hashfn(dev,block)]

/**
 * remove_from_queues - 把缓冲块从哈希队列和空闲链表中摘除
 * @bh: 要摘除的 buffer_head
 *
 * 缓冲区头同时挂在哈希队列和空闲（LRU）双向链表中，因此两处都要解除链接；
 * 若摘除的是链表头或哈希链头，还要相应更新 free_list/hash_table[]。
 */
static inline void remove_from_queues(struct buffer_head * bh)
{
/* remove from hash-queue */
	if (bh->b_next)
		bh->b_next->b_prev = bh->b_prev;
	if (bh->b_prev)
		bh->b_prev->b_next = bh->b_next;
	if (hash(bh->b_dev,bh->b_blocknr) == bh)
		hash(bh->b_dev,bh->b_blocknr) = bh->b_next;
/* remove from free list */
	if (!(bh->b_prev_free) || !(bh->b_next_free))
		panic("Free block list corrupted");
	bh->b_prev_free->b_next_free = bh->b_next_free;
	bh->b_next_free->b_prev_free = bh->b_prev_free;
	if (free_list == bh)
		free_list = bh->b_next_free;
}

/**
 * insert_into_queues - 把缓冲块插入空闲链表和哈希队列
 * @bh: 要插入的 buffer_head
 *
 * 先挂到空闲（LRU）链表的末尾（最近最少使用的一端）；若已关联设备（b_dev 非 0），
 * 再按 (dev,block) 挂入相应哈希队列的头部。
 */
static inline void insert_into_queues(struct buffer_head * bh)
{
/* put at end of free list */
	bh->b_next_free = free_list;
	bh->b_prev_free = free_list->b_prev_free;
	free_list->b_prev_free->b_next_free = bh;
	free_list->b_prev_free = bh;
/* put the buffer in new hash-queue if it has a device */
	bh->b_prev = NULL;
	bh->b_next = NULL;
	if (!bh->b_dev)
		return;
	bh->b_next = hash(bh->b_dev,bh->b_blocknr);
	hash(bh->b_dev,bh->b_blocknr) = bh;
	bh->b_next->b_prev = bh;
}

/**
 * find_buffer - 在哈希表中查找指定设备号和逻辑块号的缓冲块
 * @dev: 设备号
 * @block: 逻辑块号
 *
 * 沿 hash(dev,block) 链逐个比较 b_dev 和 b_blocknr。
 *
 * Return: 找到返回对应 buffer_head 指针，否则返回 NULL。
 */
static struct buffer_head * find_buffer(int dev, int block)
{		
	struct buffer_head * tmp;

	for (tmp = hash(dev,block) ; tmp != NULL ; tmp = tmp->b_next)
		if (tmp->b_dev==dev && tmp->b_blocknr==block)
			return tmp;
	return NULL;
}

/*
 * Why like this, I hear you say... The reason is race-conditions.
 * As we don't lock buffers (unless we are readint them, that is),
 * something might happen to it while we sleep (ie a read-error
 * will force it bad). This shouldn't really happen currently, but
 * the code is ready.
 */
/**
 * get_hash_table - 取得哈希表中指定块并增加引用计数
 * @dev: 设备号
 * @block: 逻辑块号
 *
 * 找到缓冲块后先递增 b_count，再等待其解锁；由于睡眠期间该块可能被移作他用，
 * 醒来后必须重新核对 b_dev/b_blocknr，不符则递减计数并重新查找。
 *
 * Return: 成功返回 buffer_head 指针；哈希表中没有对应块时返回 NULL。
 */
struct buffer_head * get_hash_table(int dev, int block)
{
	struct buffer_head * bh;

	for (;;) {
		if (!(bh=find_buffer(dev,block)))
			return NULL;
		bh->b_count++;
		wait_on_buffer(bh);
		if (bh->b_dev == dev && bh->b_blocknr == block)
			return bh;
		bh->b_count--;
	}
}

/*
 * 坏度：b_dirt 左移一位再加上 b_lock。值越小越适合作为空闲块；
 * 为 0 表示既干净又未锁定，是最理想的缓冲区。
 */
#define BADNESS(bh) (((bh)->b_dirt<<1)+(bh)->b_lock)
/*
 * Ok, this is getblk, and it isn't very clear, again to hinder
 * race-conditions. Most of the code is seldom used, (ie repeating),
 * so it should be much more efficient than it looks.
 *
 * The algoritm is changed: hopefully better, and an elusive bug removed.
 */
/**
 * getblk - 取得指定设备号和逻辑块号的缓冲块
 * @dev: 设备号
 * @block: 逻辑块号
 *
 * 先在哈希表中查找；找不到则从 free_list 指向的空闲（LRU）链表中挑选坏度最小的
 * 缓冲块。若选中的块被锁定或已脏，则等待或同步；睡眠期间该块可能被其他进程占用，
 * 因此醒来后要重复检查，最后把它从原队列摘除并关联到给定 dev/block。
 *
 * Return: 返回已置 b_count=1 的 buffer_head 指针；无空闲块时睡眠等待，不会返回 NULL。
 */
struct buffer_head * getblk(int dev,int block)
{
	struct buffer_head * tmp, * bh;

repeat:
	/* 所需块已在哈希表中，直接返回 */
	if (bh = get_hash_table(dev,block))
		return bh;
	/* 从 LRU 链表头开始，寻找坏度最小的空闲缓冲块 */
	tmp = free_list;
	do {
		if (tmp->b_count)
			continue;
		if (!bh || BADNESS(tmp)<BADNESS(bh)) {
			bh = tmp;
			if (!BADNESS(tmp))
				break;
		}
/* and repeat until we find something good */
	} while ((tmp = tmp->b_next_free) != free_list);
	/* 没有可用的空闲块，睡眠等待其他进程释放缓冲区 */
	if (!bh) {
		sleep_on(&buffer_wait);
		goto repeat;
	}
	wait_on_buffer(bh);
	/* 等待期间该块可能已被别的进程引用 */
	if (bh->b_count)
		goto repeat;
	/* 若该块已脏，先同步其设备并等待写完成 */
	while (bh->b_dirt) {
		sync_dev(bh->b_dev);
		wait_on_buffer(bh);
		if (bh->b_count)
			goto repeat;
	}
/* NOTE!! While we slept waiting for this block, somebody else might */
/* already have added "this" block to the cache. check it */
	/* 睡眠期间别人可能已把同一块加入缓存，最后再检查一次 */
	if (find_buffer(dev,block))
		goto repeat;
/* OK, FINALLY we know that this buffer is the only one of it's kind, */
/* and that it's unused (b_count=0), unlocked (b_lock=0), and clean */
	/* 至此确认该块唯一、未使用、未锁定且干净，可以占用 */
	bh->b_count=1;
	bh->b_dirt=0;
	bh->b_uptodate=0;
	remove_from_queues(bh);
	bh->b_dev=dev;
	bh->b_blocknr=block;
	insert_into_queues(bh);
	return bh;
}

/**
 * brelse - 释放对缓冲块的一次引用
 * @buf: 要释放的 buffer_head；为 NULL 时直接返回
 *
 * 等待该块的 I/O 完成后递减 b_count。若减前已为 0 说明重复释放，调用 panic。
 * 最后唤醒等待空闲缓冲区的进程。
 */
void brelse(struct buffer_head * buf)
{
	if (!buf)
		return;
	wait_on_buffer(buf);
	if (!(buf->b_count--))
		panic("Trying to free free buffer");
	wake_up(&buffer_wait);
}

/*
 * bread() reads a specified block and returns the buffer that contains
 * it. It returns NULL if the block was unreadable.
 */
/**
 * bread - 读取指定逻辑块并返回其缓冲区
 * @dev: 设备号
 * @block: 逻辑块号
 *
 * 先用 getblk() 取得缓冲块；若 b_uptodate 已置位则直接返回，否则调用
 * ll_rw_block() 启动读操作并等待完成。若所需块已在缓冲区中则不必再次读盘。
 *
 * Return: 成功返回包含该块数据的 buffer_head 指针；读失败时释放缓冲块并返回 NULL。
 */
struct buffer_head * bread(int dev,int block)
{
	struct buffer_head * bh;

	if (!(bh=getblk(dev,block)))
		panic("bread: getblk returned NULL\n");
	/* 缓冲区中已是有效数据，直接返回 */
	if (bh->b_uptodate)
		return bh;
	/* 否则启动读操作并等待完成 */
	ll_rw_block(READ,bh);
	wait_on_buffer(bh);
	if (bh->b_uptodate)
		return bh;
	/* 读失败：释放缓冲区并返回 NULL */
	brelse(bh);
	return NULL;
}

/*
 * 把 from 处的一个逻辑块（1024 字节）复制到 to 处：
 * 用 rep movsl 每次复制 4 字节，共复制 BLOCK_SIZE/4 次。
 */
#define COPYBLK(from,to) \
__asm__("cld\n\t" \
	"rep\n\t" \
	"movsl\n\t" \
	::"c" (BLOCK_SIZE/4),"S" (from),"D" (to) \
	:"cx","di","si")

/*
 * bread_page reads four buffers into memory at the desired address. It's
 * a function of its own, as there is some speed to be got by reading them
 * all at the same time, not waiting for one to be read, and then another
 * etc.
 */
/**
 * bread_page - 一次读取最多四个逻辑块到指定内存地址
 * @address: 目标内存地址
 * @dev: 设备号
 * @b: 长度为 4 的逻辑块号数组，0 表示该位置无对应块
 *
 * 先对 4 个块分别取得缓冲区并同时发出读请求，再逐块等待完成并用 COPYBLK()
 * 把数据复制到 address 开始的连续页面，最后释放各缓冲块。同时提交请求比
 * 逐块读并等待更快。
 */
void bread_page(unsigned long address,int dev,int b[4])
{
	struct buffer_head * bh[4];
	int i;

	/* 先对 4 个块分别取得缓冲区并发出读请求 */
	for (i=0 ; i<4 ; i++)
		if (b[i]) {
			if (bh[i] = getblk(dev,b[i]))
				if (!bh[i]->b_uptodate)
					ll_rw_block(READ,bh[i]);
		} else
			bh[i] = NULL;
	/* 再逐块等待读完，把数据复制到用户页面 */
	for (i=0 ; i<4 ; i++,address += BLOCK_SIZE)
		if (bh[i]) {
			wait_on_buffer(bh[i]);
			if (bh[i]->b_uptodate)
				COPYBLK((unsigned long) bh[i]->b_data,address);
			brelse(bh[i]);
		}
}

/*
 * Ok, breada can be used as bread, but additionally to mark other
 * blocks for reading as well. End the argument list with a negative
 * number.
 */
/**
 * breada - 读取指定块并预读后续块
 * @dev: 设备号
 * @first: 调用者真正需要的第一个逻辑块号
 *
 * 像 bread() 一样读取并返回 first 对应的块，同时对可变参数表中列出的其他块提交
 * READA 预读请求并立即释放其引用，以提高顺序访问速度。参数表以负数结束，
 * 例如 breada(dev, first, second, third, -1)。
 *
 * Return: 成功返回第一个块的 buffer_head 指针；读失败时释放并返回 NULL。
 */
struct buffer_head * breada(int dev,int first, ...)
{
	va_list args;
	struct buffer_head * bh, *tmp;

	va_start(args,first);
	/* 读取第一个块，这是调用者真正需要的块 */
	if (!(bh=getblk(dev,first)))
		panic("bread: getblk returned NULL\n");
	if (!bh->b_uptodate)
		ll_rw_block(READ,bh);
	/* 其余块只发出预读请求，并立即放弃对它们的引用 */
	while ((first=va_arg(args,int))>=0) {
		tmp=getblk(dev,first);
		if (tmp) {
			if (!tmp->b_uptodate)
				ll_rw_block(READA,bh);
			tmp->b_count--;
		}
	}
	va_end(args);
	/* 最后等待第一个块读完；成功返回缓冲区，否则释放并返回 NULL */
	wait_on_buffer(bh);
	if (bh->b_uptodate)
		return bh;
	brelse(bh);
	return (NULL);
}

/**
 * buffer_init - 初始化高速缓冲区
 * @buffer_end: 缓冲区可占用的最高地址
 *
 * 数据块从 buffer_end 向低地址划分（每块 1KB），缓冲区头从 start_buffer 向高地址
 * 生长，直到二者相遇。所有缓冲区头用 b_prev_free/b_next_free 组成环形空闲链表，
 * 哈希表清空。640KB~1MB 是显示内存和 BIOS ROM 区，划分到 1MB 时跳到 0xA0000 继续。
 */
void buffer_init(long buffer_end)
{
	struct buffer_head * h = start_buffer;
	void * b;
	int i;

	/* 若高端正好是 1MB，则从 640KB 开始，跳过 640KB~1MB 的保留区 */
	if (buffer_end == 1<<20)
		b = (void *) (640*1024);
	else
		b = (void *) buffer_end;
	/* 数据块向低地址、缓冲区头向高地址生长，直到二者相遇 */
	while ( (b -= BLOCK_SIZE) >= ((void *) (h+1)) ) {
		h->b_dev = 0;
		h->b_dirt = 0;
		h->b_count = 0;
		h->b_lock = 0;
		h->b_uptodate = 0;
		h->b_wait = NULL;
		h->b_next = NULL;
		h->b_prev = NULL;
		h->b_data = (char *) b;
		h->b_prev_free = h-1;
		h->b_next_free = h+1;
		h++;
		NR_BUFFERS++;
		/* 划分到 1MB 处时跳到 640KB，跳过显示内存和 ROM 区 */
		if (b == (void *) 0x100000)
			b = (void *) 0xA0000;
	}
	h--;
	/* 首尾相接，free_list 指向第一个缓冲区，形成环形空闲链表 */
	free_list = start_buffer;
	free_list->b_prev_free = h;
	h->b_next_free = free_list;
	/* 哈希表初始为空 */
	for (i=0;i<NR_HASH;i++)
		hash_table[i]=NULL;
}	
