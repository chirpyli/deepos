/*
 *  linux/kernel/blk_drv/ramdisk.c
 *
 *  Written by Theodore Ts'o, 12/2/91
 */
/* 内存虚拟盘（Ram Disk）驱动程序：用物理内存模拟磁盘，数据交换只需内存复制。 */

#include <string.h>

#include <linux/config.h>
#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <asm/system.h>
#include <asm/segment.h>
#include <asm/memory.h>

/* 块设备驱动程序必须先定义主设备号，再包含 blk.h。 */
#define MAJOR_NR 1
#include "blk.h"

/* rd_start 是虚拟盘占用的物理内存起始地址；rd_length 是盘区字节长度。 */
char	*rd_start;
int	rd_length = 0;

/**
 * do_rd_request - 虚拟盘的请求处理函数
 *
 * 把请求项的起始扇区换算成内存地址，检查次设备号和访问范围；
 * WRITE 把请求项缓冲区的数据复制到盘区，READ 则反向复制。由于不涉及
 * 外部控制器，整个读写都在本函数中同步完成，处理完一个请求后继续下一个。
 */
void do_rd_request(void)
{
	int	len;
	char	*addr;

	INIT_REQUEST;
	/* 左移 9 位即乘以 512，把扇区号换算成字节偏移；len 是本次读写的字节数。 */
	addr = rd_start + (CURRENT->sector << 9);
	len = CURRENT->nr_sectors << 9;
	/* 只接受次设备号 1；越界请求按失败结束，然后跳回 repeat 处理下一请求。 */
	if ((MINOR(CURRENT->dev) != 1) || (addr+len > rd_start+rd_length)) {
		end_request(0);
		goto repeat;
	}
	/* 写盘：把内存缓冲区中的数据复制到虚拟盘；读盘：把虚拟盘数据复制到缓冲区。 */
	if (CURRENT-> cmd == WRITE) {
		(void ) memcpy(addr,
			      CURRENT->buffer,
			      len);
	} else if (CURRENT->cmd == READ) {
		(void) memcpy(CURRENT->buffer, 
			      addr,
			      len);
	} else
		panic("unknown ramdisk-command");
	/* 本次请求成功：设置更新标志、解锁缓冲区，并切到下一请求。 */
	end_request(1);
	goto repeat;
}

/*
 * Returns amount of memory which needs to be reserved.
 */
/**
 * rd_init - 初始化虚拟盘
 * @mem_start: 虚拟盘在物理内存中的起始地址
 * @length: 虚拟盘的字节长度
 *
 * 登记请求处理函数，记录虚拟盘在物理内存中的起始地址和长度，并把整个盘区清零。
 *
 * Return: 返回需要在物理内存中为虚拟盘保留的字节数（即 length）。
 */
long rd_init(long mem_start, int length)
{
	int	i;
	char	*cp;

	blk_dev[MAJOR_NR].request_fn = DEVICE_REQUEST;
	rd_start = (char *) mem_start;
	rd_length = length;
	cp = rd_start;
	for (i=0; i < length; i++)
		*cp++ = '\0';
	return(length);
}

/*
 * If the root device is the ram disk, try to load it.
 * In order to do this, the root device is originally set to the
 * floppy, and we later change it to be ram disk.
 */
/**
 * rd_load - 尝试把启动软盘上的根文件系统映像加载到虚拟盘
 *
 * 只有虚拟盘存在、当前根设备是软盘，并且软盘第 256 块开始处有合法 MINIX
 * 文件系统超级块时才加载；加载成功后把 ROOT_DEV 改为虚拟盘设备号 0x0101，
 * 否则按普通软盘启动继续处理。
 */
void rd_load(void)
{
	struct buffer_head *bh;
	struct super_block	s;
	int		block = 256;	/* Start at block 256 */
	/* 根文件系统映像被约定放在启动盘的第 256 块开始处，超级块在其后一块。 */
	int		i = 1;
	int		nblocks;
	char		*cp;		/* Move pointer */
	
	/* 没有配置虚拟盘，或根设备不是软盘时，无需尝试从软盘加载映像。 */
	if (!rd_length)
		return;
	printk("Ram disk: %d bytes, starting at 0x%x\n", rd_length,
		(int) rd_start);
	if (MAJOR(ROOT_DEV) != 2)
		return;
	/* 预读超级块及其前后块；返回的 bh 指向超级块所在的缓冲区。 */
	bh = breada(ROOT_DEV,block+1,block,block+2,-1);
	if (!bh) {
		printk("Disk error while looking for ramdisk!\n");
		return;
	}
	*((struct d_super_block *) &s) = *((struct d_super_block *) bh->b_data);
	brelse(bh);
	if (s.s_magic != SUPER_MAGIC)
		/* No ram disk image present, assume normal floppy boot */
		/* 超级块魔数不对，说明该处没有虚拟盘映像，按普通软盘引导处理。 */
		return;
	/* 由超级块中的逻辑块数和区段大小算出映像占用的 1KB 块数。 */
	nblocks = s.s_nzones << s.s_log_zone_size;
	if (nblocks > (rd_length >> BLOCK_SIZE_BITS)) {
		printk("Ram disk image too big!  (%d blocks, %d avail)\n", 
			nblocks, rd_length >> BLOCK_SIZE_BITS);
		return;
	}
	printk("Loading %d bytes into ram disk... 0000k", 
		nblocks << BLOCK_SIZE_BITS);
	/* 逐块把磁盘上的根文件系统映像复制到虚拟盘，cp 指向虚拟盘当前写入位置。 */
	cp = rd_start;
	while (nblocks) {
		/* 剩余块数较多时用预读，最后两块用普通读。 */
		if (nblocks > 2) 
			bh = breada(ROOT_DEV, block, block+1, block+2, -1);
		else
			bh = bread(ROOT_DEV, block);
		if (!bh) {
			printk("I/O error on block %d, aborting load\n", 
				block);
			return;
		}
		/* 把缓冲区中的一块数据复制到虚拟盘当前位置，然后释放缓冲区。 */
		(void) memcpy(cp, bh->b_data, BLOCK_SIZE);
		brelse(bh);
		printk("\010\010\010\010\010%4dk",i);
		cp += BLOCK_SIZE;
		block++;
		nblocks--;
		i++;
	}
	printk("\010\010\010\010\010done \n");
	/* 加载完成，后续从虚拟盘（主设备 1、次设备 1）挂载根文件系统。 */
	ROOT_DEV=0x0101;
}
