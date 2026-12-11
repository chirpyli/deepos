/*
 *  linux/kernel/blk_dev/ll_rw.c
 *
 * (C) 1991 Linus Torvalds
 */

/*
 * This handles all read/write requests to block devices
 */
/* 本文件处理块设备的所有读/写请求，是系统其他部分访问块设备的低级接口。 */
#include <errno.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/system.h>

#include "blk.h"

/*
 * The request-struct contains all necessary data
 * to load a nr of sectors into memory
 */
/* 所有块设备共用的请求项数组，共 NR_REQUEST 项。 */
struct request request[NR_REQUEST];

/*
 * used to wait on when there are no free requests
 */
/* 没有空闲请求项时，进程在这个等待队列上睡眠。 */
struct task_struct * wait_for_request = NULL;

/* blk_dev_struct is:
 *	do_request-address
 *	next-request
 */
/*
 * 块设备表以主设备号为索引：每项保存该设备的请求处理函数和当前请求项。
 * 各块设备驱动程序初始化时把自己的 request_fn 填入表中；这里先全部置空。
 */
struct blk_dev_struct blk_dev[NR_BLK_DEV] = {
	{ NULL, NULL },		/* no_dev */
	{ NULL, NULL },		/* dev mem */
	{ NULL, NULL },		/* dev fd */
	{ NULL, NULL },		/* dev hd */
	{ NULL, NULL },		/* dev ttyx */
	{ NULL, NULL },		/* dev tty */
	{ NULL, NULL }		/* dev lp */
};

/**
 * lock_buffer - 锁定缓冲块
 * @bh: 指向要锁定的缓冲块头
 *
 * 若缓冲区已被其他任务锁定，则不可中断地睡眠，直到被明确唤醒；
 * 然后置 b_lock，使本次块设备 I/O 独占该缓冲区。cli/sti 保证测试与置位的原子性。
 */
static inline void lock_buffer(struct buffer_head * bh)
{
	cli();
	while (bh->b_lock)
		sleep_on(&bh->b_wait);
	bh->b_lock=1;
	sti();
}

/**
 * unlock_buffer - 解锁缓冲块
 * @bh: 指向要解锁的缓冲块头
 *
 * 清除 b_lock 标志并唤醒等待该缓冲区的任务；若缓冲区本来未锁定则打印警告。
 */
static inline void unlock_buffer(struct buffer_head * bh)
{
	if (!bh->b_lock)
		printk("ll_rw_block.c: buffer not locked\n\r");
	bh->b_lock = 0;
	wake_up(&bh->b_wait);
}

/*
 * add-request adds a request to the linked list.
 * It disables interrupts so that it can muck with the
 * request-lists in peace.
 */
/**
 * add_request - 把已填好的请求项加入指定设备的请求队列
 * @dev: 指向目标块设备的 blk_dev_struct
 * @req: 指向要加入的请求项
 *
 * 关中断后先清空新请求项的链表指针和缓冲区脏标志。若设备当前没有请求项，
 * 就把它设为当前请求项并立即调用设备请求处理函数；否则用电梯算法在链表中
 * 找到合适位置插入，使磁头尽量按接近顺序移动。
 */
static void add_request(struct blk_dev_struct * dev, struct request * req)
{
	struct request * tmp;

	/* 新请求项还没有后继项；接着关中断，并清除缓冲区的脏标志。 */
	req->next = NULL;
	cli();
	if (req->bh)
		req->bh->b_dirt = 0;
	/* 设备空闲：把它设为当前请求并立即启动；否则进入下面的链表插入逻辑。 */
	if (!(tmp = dev->current_request)) {
		dev->current_request = req;
		sti();
		(dev->request_fn)();
		return;
	}
	/* 用 IN_ORDER 比较相邻请求，找到插入点后把新请求接入链表。 */
	for ( ; tmp->next ; tmp=tmp->next)
		if ((IN_ORDER(tmp,req) ||
		    !IN_ORDER(tmp,tmp->next)) &&
		    IN_ORDER(req,tmp->next))
			break;
	req->next=tmp->next;
	tmp->next=req;
	sti();
}

/**
 * make_request - 创建请求项并加入设备的请求队列
 * @major: 主设备号
 * @rw: 读写命令（READ/WRITE/READA/WRITEA）
 * @bh: 指向数据缓冲块头
 *
 * READA/WRITEA 是预读/预写，缓冲区已锁定就放弃，否则退化为普通 READ/WRITE。
 * 先锁定缓冲区并检查是否真的需要 I/O；然后按读写类型从请求数组中申请空闲项
 * （写操作只能占用前 2/3，后 1/3 留给读操作），填好请求信息后调用 add_request()
 * 把请求加入相应设备的队列。真正的 I/O 由设备 request_fn() 完成。
 */
static void make_request(int major,int rw, struct buffer_head * bh)
{
	struct request * req;
	int rw_ahead;

/* WRITEA/READA is special case - it is not really needed, so if the */
/* buffer is locked, we just forget about it, else it's a normal read */
/* READA/WRITEA 是预读/预写：缓冲区已锁定就放弃；否则退化为普通 READ/WRITE。 */
	if (rw_ahead = (rw == READA || rw == WRITEA)) {
		if (bh->b_lock)
			return;
		if (rw == READA)
			rw = READ;
		else
			rw = WRITE;
	}
	if (rw!=READ && rw!=WRITE)
		panic("Bad block dev command, must be R/W/RA/WA");
	/*
	 * 先锁定缓冲区，再判断是否真的需要 I/O：写操作但缓冲区不脏、读操作但缓冲区
	 * 已更新，都无需访问块设备，直接解锁返回即可。
	 */
	lock_buffer(bh);
	if ((rw == WRITE && !bh->b_dirt) || (rw == READ && bh->b_uptodate)) {
		unlock_buffer(bh);
		return;
	}
repeat:
/*
 * 申请空闲请求项。读操作可以使用整个数组；写操作只能占用前 2/3，
 * 后 1/3 专门留给读操作，因为读操作优先。
 */
/* we don't allow the write-requests to fill up the queue completely:
 * we want some room for reads: they take precedence. The last third
 * of the requests are only for reads.
 */
	if (rw == READ)
		req = request+NR_REQUEST;
	else
		req = request+((NR_REQUEST*2)/3);
/* find an empty request */
/* 从后向前查找 dev < 0 的空闲请求项。 */
	while (--req >= request)
		if (req->dev<0)
			break;
/* if none found, sleep on new requests: check for rw_ahead */
/* 没有空闲项：预读/预写直接放弃，普通请求睡眠后重试。 */
	if (req < request) {
		if (rw_ahead) {
			unlock_buffer(bh);
			return;
		}
		sleep_on(&wait_for_request);
		goto repeat;
	}
/* fill up the request-info, and add it to the queue */
/*
 * 填写请求项：块号左移一位转换为 512 字节扇区号，一个 1KB 逻辑块对应两个扇区。
 * 填好后调用 add_request() 把请求加入相应设备的队列。
 */
	req->dev = bh->b_dev;
	req->cmd = rw;
	req->errors=0;
	req->sector = bh->b_blocknr<<1;
	req->nr_sectors = 2;
	req->buffer = bh->b_data;
	req->waiting = NULL;
	req->bh = bh;
	req->next = NULL;
	add_request(major+blk_dev,req);
}

/**
 * ll_rw_block - 低级块读写接口
 * @rw: 读写命令（READ/WRITE/READA/WRITEA）
 * @bh: 指向数据缓冲块头
 *
 * 根据缓冲块头中的设备号取得主设备号，若设备不存在或没有请求处理函数则
 * 打印错误并返回；否则创建请求项并插入该设备的请求队列。
 */
void ll_rw_block(int rw, struct buffer_head * bh)
{
	unsigned int major;

	if ((major=MAJOR(bh->b_dev)) >= NR_BLK_DEV ||
	!(blk_dev[major].request_fn)) {
		printk("Trying to read nonexistent block-device\n\r");
		return;
	}
	make_request(major,rw,bh);
}

/**
 * blk_dev_init - 初始化请求数组
 *
 * 把所有请求项置为空闲（dev = -1），并清空链表指针。
 */
void blk_dev_init(void)
{
	int i;

	for (i=0 ; i<NR_REQUEST ; i++) {
		request[i].dev = -1;
		request[i].next = NULL;
	}
}
