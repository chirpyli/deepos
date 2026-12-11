#ifndef _BLK_H
#define _BLK_H

#define NR_BLK_DEV	7
/* NR_BLK_DEV 是块设备表的项数，这里为 7 种主设备号预留表项。 */
/*
 * NR_REQUEST is the number of entries in the request-queue.
 * NOTE that writes may use only the low 2/3 of these: reads
 * take precedence.
 *
 * 32 seems to be a reasonable number: enough to get some benefit
 * from the elevator-mechanism, but not so much as to lock a lot of
 * buffers when they are in the queue. 64 seems to be too many (easily
 * long pauses in reading when heavy writing/syncing is going on)
 */
/*
 * NR_REQUEST 是请求队列中请求项的总数。
 * 注意写操作只能使用这些项中的低端 2/3，读操作享有优先权。
 *
 * 32 是一个较合理的数目：既足以从电梯算法中获得收益，又不会在请求项锁住
 * 缓冲区时占用太多资源；64 则太多，在大量写盘或同步时容易造成读操作长时间停顿。
 */
#define NR_REQUEST	32

/*
 * Ok, this is an expanded form so that we can use the same
 * request for paging requests when that is implemented. In
 * paging, 'bh' is NULL, and 'waiting' is used to wait for
 * read/write completion.
 */
/*
 * 这是请求结构的扩展形式，便于以后实现分页请求时复用同一个结构。
 * 在分页请求中 bh 为 NULL，waiting 用于等待读/写完成。
 *
 * dev 是设备号，-1 表示该项空闲；cmd 是 READ 或 WRITE；errors 记录错误次数；
 * sector 和 nr_sectors 给出起始扇区及扇区数；buffer 是内存数据区；waiting 是
 * 等待该请求完成的进程；bh 是缓冲区头指针；next 把请求项串成链表。
 */
struct request {
	int dev;		/* -1 if no request */
	int cmd;		/* READ or WRITE */
	int errors;
	unsigned long sector;
	unsigned long nr_sectors;
	char * buffer;
	struct task_struct * waiting;
	struct buffer_head * bh;
	struct request * next;
};

/*
 * This is used in the elevator algorithm: Note that
 * reads always go before writes. This is natural: reads
 * are much more time-critical than writes.
 */
/*
 * IN_ORDER 用于电梯算法：依据命令、设备号和起始扇区判断两个请求项的先后顺序。
 * 读操作排在写操作之前，因为读操作对时间的要求更严格；同类型请求再按设备号和
 * 扇区号排序，以减小磁头移动距离。ll_rw_blk.c 中的 add_request() 用它把新请求
 * 插入请求队列，从而形成 I/O 调度顺序。
 */
#define IN_ORDER(s1,s2) \
((s1)->cmd<(s2)->cmd || (s1)->cmd==(s2)->cmd && \
((s1)->dev < (s2)->dev || ((s1)->dev == (s2)->dev && \
(s1)->sector < (s2)->sector)))

/* 每个块设备表项记录该设备的请求处理函数和当前正在处理的请求项。 */
struct blk_dev_struct {
	void (*request_fn)(void);
	struct request * current_request;
};

/*
 * blk_dev 是以主设备号为索引的块设备表；request 是所有块设备共享的请求项数组；
 * wait_for_request 是没有空闲请求项时进程等待的队列。
 */
extern struct blk_dev_struct blk_dev[NR_BLK_DEV];
extern struct request request[NR_REQUEST];
extern struct task_struct * wait_for_request;

#ifdef MAJOR_NR

/*
 * 块设备驱动程序必须在包含本头文件之前定义 MAJOR_NR，下面才能为它生成正确的
 * 设备名、请求函数、中断处理函数以及取次设备号的宏。
 */

/*
 * Add entries as needed. Currently the only block devices
 * supported are hard-disks and floppies.
 */
/* 目前支持主设备号 1、2、3，分别对应内存虚拟盘、软盘和硬盘。 */

#if (MAJOR_NR == 1)
/* 主设备号 1：内存虚拟盘。次设备号只用低 3 位；虚拟盘无需启动/关闭电机。 */
/* ram disk */
#define DEVICE_NAME "ramdisk"
#define DEVICE_REQUEST do_rd_request
#define DEVICE_NR(device) ((device) & 7)
#define DEVICE_ON(device) 
#define DEVICE_OFF(device)

#elif (MAJOR_NR == 2)
/* 主设备号 2：软盘。次设备号低 2 位表示驱动器 0～3，高 2 位表示软盘类型。 */
/* floppy */
#define DEVICE_NAME "floppy"
#define DEVICE_INTR do_floppy
#define DEVICE_REQUEST do_fd_request
#define DEVICE_NR(device) ((device) & 3)
#define DEVICE_ON(device) floppy_on(DEVICE_NR(device))
#define DEVICE_OFF(device) floppy_off(DEVICE_NR(device))

#elif (MAJOR_NR == 3)
/* 主设备号 3：硬盘。每个硬盘可分成 5 个次设备，因此用次设备号除以 5 得到盘号。 */
/* harddisk */
#define DEVICE_NAME "harddisk"
#define DEVICE_INTR do_hd
#define DEVICE_REQUEST do_hd_request
#define DEVICE_NR(device) (MINOR(device)/5)
#define DEVICE_ON(device)
#define DEVICE_OFF(device)

#elif
/* 其他主设备号不是已知块设备，编译在此报错。 */
/* unknown blk device */
#error "unknown blk device"

#endif

/*
 * CURRENT 是本设备当前正在处理的请求项；CURRENT_DEV 从请求项的设备号中取出
 * 次设备号，以便驱动代码定位具体的驱动器或分区。
 */
#define CURRENT (blk_dev[MAJOR_NR].current_request)
#define CURRENT_DEV DEVICE_NR(CURRENT->dev)

/*
 * 若设备定义了 DEVICE_INTR，就把同名全局变量定义为该设备的中断回调指针，
 * 初值为 NULL；DEVICE_REQUEST 则声明为本设备的静态请求处理函数。
 */
#ifdef DEVICE_INTR
void (*DEVICE_INTR)(void) = NULL;
#endif
static void (DEVICE_REQUEST)(void);

/* 解锁指定的缓冲块：清除 b_lock，并唤醒等待该缓冲块的进程。 */
extern inline void unlock_buffer(struct buffer_head * bh)
{
	if (!bh->b_lock)
		printk(DEVICE_NAME ": free buffer being unlocked\n");
	bh->b_lock=0;
	wake_up(&bh->b_wait);
}

/*
 * 结束当前请求项：关闭设备，根据 uptodate 设置缓冲区更新标志并解锁缓冲区；
 * 若操作失败则报告 I/O 错误。随后唤醒等待该请求和等待空闲请求项的进程，释放
 * 当前请求项，并把 CURRENT 指向链表中的下一个请求。
 */
extern inline void end_request(int uptodate)
{
	DEVICE_OFF(CURRENT->dev);
	if (CURRENT->bh) {
		CURRENT->bh->b_uptodate = uptodate;
		unlock_buffer(CURRENT->bh);
	}
	if (!uptodate) {
		printk(DEVICE_NAME " I/O error\n\r");
		printk("dev %04x, block %d\n\r",CURRENT->dev,
			CURRENT->bh->b_blocknr);
	}
	wake_up(&CURRENT->waiting);
	wake_up(&wait_for_request);
	CURRENT->dev = -1;
	CURRENT = CURRENT->next;
}

/*
 * 块设备请求处理函数入口的统一初始化宏：若本设备没有请求项则返回；若当前
 * 请求项的主设备号与驱动程序不符，或其缓冲区未被锁定，都说明请求队列已被
 * 破坏，令内核停机。repeat 标号供各驱动程序在处理完一个请求后继续下一请求。
 */
#define INIT_REQUEST \
repeat: \
	if (!CURRENT) \
		return; \
	if (MAJOR(CURRENT->dev) != MAJOR_NR) \
		panic(DEVICE_NAME ": request list destroyed"); \
	if (CURRENT->bh) { \
		if (!CURRENT->bh->b_lock) \
			panic(DEVICE_NAME ": block not locked"); \
	}

#endif

#endif
