/*
 *  linux/kernel/hd.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * This is the low-level hd interrupt support. It traverses the
 * request-list, using interrupts to jump between functions. As
 * all the functions are called within interrupts, we may not
 * sleep. Special care is recommended.
 * 
 *  modified by Drew Eckhardt to check nr of hd's from the CMOS.
 */
/*
 * 该文件是底层硬盘中断支持程序，主要用于遍历请求队列，并利用中断在各函数之间跳转。
 * 由于所有函数都在中断上下文中调用，因此不能睡眠，需要特别小心。
 *
 * 由 Drew Eckhardt 修改，利用 CMOS 中的信息检测系统中硬盘的数量。
 */

#include <linux/config.h>	/* 内核配置头文件：决定硬盘类型（HD_TYPE）等选项目 */
#include <linux/sched.h>	/* 调度头文件：定义任务结构、进程 0 数据等 */
#include <linux/fs.h>		/* 文件系统头文件：定义文件表结构等 */
#include <linux/kernel.h>	/* 内核头文件：常用内核函数原型 */
#include <linux/hdreg.h>	/* 硬盘参数头文件：定义控制器端口、状态位、命令码等 */
#include <asm/system.h>		/* 系统头文件：定义设置/清除中断门等内联汇编宏 */
#include <asm/io.h>			/* I/O 头文件：定义端口读写宏 */
#include <asm/segment.h>	/* 段操作头文件：定义与段寄存器相关的内联函数 */

/* 硬盘主设备号为 3；必须在包含 blk.h 之前定义，blk.h 中的宏依赖它。 */
#define MAJOR_NR 3
#include "blk.h"			/* 块设备通用头文件：定义请求结构、设备结构等 */

/* 读取 CMOS 参数的宏：先向 0x70 端口写 0x80|addr 选择地址，再从 0x71 端口读出数据。 */
#define CMOS_READ(addr) ({ \
outb_p(0x80|addr,0x70); \
inb_p(0x71); \
})

/* Max read/write errors/sector */
#define MAX_ERRORS	7	/* 读写一个扇区时允许的最大出错次数 */
#define MAX_HD		2	/* 系统支持的最大硬盘数 */

static void recal_intr(void);	/* 重新校正（复位寻道）中断处理函数声明 */

static int recalibrate = 1;		/* 重新校正标志：置位时先让磁头回到 0 道 */
static int reset = 1;			/* 复位标志：置位时先复位硬盘控制器 */

/*
 *  This struct defines the HD's and their types.
 */
/*
 * 硬盘信息结构（Hard Disk Information Struct）。各字段依次为：
 * 磁头数、每磁道扇区数、柱面数、写预补偿起始柱面、着陆区柱面、控制字节。
 */
struct hd_i_struct {
	int head,sect,cyl,wpcom,lzone,ctl;
	};
#ifdef HD_TYPE
/* 若在 include/linux/config.h 中定义了 HD_TYPE，则用其中的值初始化硬盘信息数组。 */
struct hd_i_struct hd_info[] = { HD_TYPE };
#define NR_HD ((sizeof (hd_info))/(sizeof (struct hd_i_struct)))	/* 计算硬盘个数 */
#else
struct hd_i_struct hd_info[] = { {0,0,0,0,0,0},{0,0,0,0,0,0} };
static int NR_HD = 0;
#endif

/* 硬盘分区结构：记录每个分区在硬盘上的起始扇区和扇区总数。
 * 每块硬盘有 5 项：下标 0 和 5 分别表示第 1、2 块硬盘的整盘参数，
 * 下标 1-4 与 6-9 分别表示两块硬盘各自的 4 个分区。 */
static struct hd_struct {
	long start_sect;	/* 分区在硬盘中的起始物理扇区号 */
	long nr_sects;		/* 分区中的扇区总数 */
} hd[5*MAX_HD]={{0,0},};

/* 读 I/O 端口宏：从端口 port 连续读入 nr 个字，存入 buf。 */
#define port_read(port,buf,nr) \
__asm__("cld;rep;insw"::"d" (port),"D" (buf),"c" (nr):"cx","di")

/* 写 I/O 端口宏：从 buf 中取 nr 个字，连续写到端口 port。 */
#define port_write(port,buf,nr) \
__asm__("cld;rep;outsw"::"d" (port),"S" (buf),"c" (nr):"cx","si")

extern void hd_interrupt(void);	/* 硬盘中断处理过程（kernel/system_call.s） */
extern void rd_load(void);		/* 加载内存盘程序（blk_drv/ramdisk.c） */

/* This may be used only once, enforced by 'static int callable' */
/**
 * sys_setup - 系统设置函数，读取硬盘参数并设置分区
 * @BIOS: 指向 setup.s 保存在 0x90080 处的硬盘参数表结构的指针
 *
 * 该函数只在初始化时调用一次，用静态变量 callable 保证只执行一次。读取 CMOS
 * 和硬盘参数表信息设置硬盘数量与分区结构 hd[]，继续加载 RAM 盘和根文件系统。
 *
 * Return: 成功返回 0；重复调用返回 -1。
 */
int sys_setup(void * BIOS)
{
	static int callable = 1;	/* 限制本函数只能被调用 1 次的标志 */
	int i,drive;
	unsigned char cmos_disks;
	struct partition *p;
	struct buffer_head * bh;

	/* 先设置 callable 标志，保证本函数只能被调用一次。 */
	if (!callable)
		return -1;
	callable = 0;
#ifndef HD_TYPE
	/* 若未定义 HD_TYPE，则读取 setup.s 留在 0x90080 处的硬盘参数表。 */
	for (drive=0 ; drive<2 ; drive++) {
		hd_info[drive].cyl = *(unsigned short *) BIOS;		/* 柱面数 */
		hd_info[drive].head = *(unsigned char *) (2+BIOS);	/* 磁头数 */
		hd_info[drive].wpcom = *(unsigned short *) (5+BIOS);	/* 写预补偿起始柱面 */
		hd_info[drive].ctl = *(unsigned char *) (8+BIOS);	/* 控制字节 */
		hd_info[drive].lzone = *(unsigned short *) (12+BIOS);	/* 着陆区柱面 */
		hd_info[drive].sect = *(unsigned char *) (14+BIOS);	/* 每磁道扇区数 */
		BIOS += 16;	/* 每块硬盘的参数表长 16 字节，指向下一块 */
	}
	/* setup.s 存放参数时，若系统中只有一块硬盘，会把第二块硬盘的 16 字节全部清零；
	 * 因此只需检查第二块硬盘的柱面数是否为 0。 */
	if (hd_info[1].cyl)
		NR_HD=2;
	else
		NR_HD=1;
#endif
	/* 此时 hd_info[] 已设置好，开始设置分区结构数组 hd[]。
	 * 数组下标 0 和 5 表示两块硬盘的整盘参数，这里先只设置表示整盘的项。 */
	for (i=0 ; i<NR_HD ; i++) {
		hd[i*5].start_sect = 0;	/* 硬盘起始扇区号 */
		hd[i*5].nr_sects = hd_info[i].head*
				hd_info[i].sect*hd_info[i].cyl;	/* 硬盘总扇区数 */
	}

	/*
		We querry CMOS about hard disks : it could be that 
		we have a SCSI/ESDI/etc controller that is BIOS
		compatable with ST-506, and thus showing up in our
		BIOS table, but not register compatable, and therefore
		not present in CMOS.

		Furthurmore, we will assume that our ST-506 drives
		<if any> are the primary drives in the system, and 
		the ones reflected as drive 1 or 2.

		The first drive is stored in the high nibble of CMOS
		byte 0x12, the second in the low nibble.  This will be
		either a 4 bit drive type or 0xf indicating use byte 0x19 
		for an 8 bit type, drive 1, 0x1a for drive 2 in CMOS.

		Needless to say, a non-zero value means we have 
		an AT controller hard disk for that drive.

		
	*/
	/*
	 * 下面查询 CMOS 中的硬盘信息：系统中可能有 SCSI/ESDI 等控制器，它在 BIOS 层面与 ST-506 兼容，
	 * 因而会出现在 BIOS 表中，但寄存器层面并不兼容，所以 CMOS 中可能没有它的记录。
	 * 此外，假设存在的 ST-506 硬盘是系统中的主硬盘，即作为硬盘 1 或硬盘 2 出现。
	 * 第一块硬盘的类型存放在 CMOS 0x12 字节的高 4 位，第二块存放在低 4 位。
	 * 该值可以是 4 位的硬盘类型，也可以是 0xf，表示改用 CMOS 0x19（硬盘 1）或 0x1a（硬盘 2）
	 * 中的 8 位类型值。总之，非 0 值表示对应驱动器是 AT 控制器兼容的硬盘。
	 */

	/* 根据上述原理检测硬盘是否为 AT 控制器兼容：读取 CMOS 0x12 中的类型值，
	 * 若低 4 位非 0 表示有 2 块硬盘；否则若高 4 位非 0 表示有 1 块；再否则没有硬盘。 */
	if ((cmos_disks = CMOS_READ(0x12)) & 0xf0)
		if (cmos_disks & 0x0f)
			NR_HD = 2;
		else
			NR_HD = 1;
	else
		NR_HD = 0;
	/* 若 NR_HD=0，两块硬盘的数据结构都清零；若 NR_HD=1，则把第二块硬盘的参数清零。 */
	for (i = NR_HD ; i < 2 ; i++) {
		hd[i*5].start_sect = 0;
		hd[i*5].nr_sects = 0;
	}
	/* 至此已确定硬盘数量。现在读取每块硬盘第 1 个扇区上的分区表，用其中的信息设置 hd[]。
	 * 先用 bread() 读取设备 0x300/0x305 的第 0 块；若返回 NULL，显示错误并死机。
	 * 再检查扇区最后两个字节是否为 0x55 0xAA，以确认分区表有效。
	 * 分区表位于扇区偏移 0x1BE 处，共 4 个分区项，分别填入 hd[1+5*drive] 到 hd[4+5*drive]；
	 * 最后释放缓冲区。 */
	for (drive=0 ; drive<NR_HD ; drive++) {
		if (!(bh = bread(0x300 + drive*5,0))) {	/* 0x300、0x305 是设备号；0 是块号 */
			printk("Unable to read partition table of drive %d\n\r",
				drive);
			panic("");
		}
		/* 检查分区表结束标志 0x55AA。 */
		if (bh->b_data[510] != 0x55 || (unsigned char)
		    bh->b_data[511] != 0xAA) {
			printk("Bad partition table on drive %d\n\r",drive);
			panic("");
		}
		p = 0x1BE + (void *)bh->b_data;	/* 分区表位于第 1 扇区的 0x1BE 处 */
		for (i=1;i<5;i++,p++) {
			hd[i+5*drive].start_sect = p->start_sect;
			hd[i+5*drive].nr_sects = p->nr_sects;
		}
		brelse(bh);	/* 释放为读取硬盘数据而申请的缓冲区 */
	}
	/* 若确实存在硬盘并读入分区表，则显示“分区表正常”信息。
	 * 接着尝试加载 RAM 盘中的根文件系统（blk_drv/ramdisk.c），最后安装根文件系统。 */
	if (NR_HD)
		printk("Partition table%s ok.\n\r",(NR_HD>1)?"s":"");
	rd_load();		/* 尝试加载 RAM 盘 */
	mount_root();	/* 安装根文件系统 */
	return (0);
}

/**
 * controller_ready - 检测并等待硬盘控制器就绪
 *
 * 读状态端口 HD_STATUS(0x1f7)，循环检查忙位（BUSY_STAT，bit7）和就绪位
 * （READY_STAT，bit6）。若状态为 0x40（就绪、不忙），说明控制器可以接收命令。
 *
 * Return: 为 0 表示等待超时出错，非 0 表示在超时前获得了就绪状态。
 */
static int controller_ready(void)
{
	int retries=10000;

	while (--retries && (inb_p(HD_STATUS)&0xc0)!=0x40);
	return (retries);	/* 返回等待循环剩余次数 */
}

/**
 * win_result - 检查硬盘执行命令后的状态
 *
 * 读取状态寄存器中的 ERR、READY、WRERR、SEEK 等位；只有 READY 与 SEEK 置位且
 * 其余相关位清除才表示命令执行成功。若 ERR_STAT 置位，则再读错误寄存器
 * HD_ERROR(0x1f1) 取回出错码。
 *
 * Return: 0 表示命令执行成功，1 表示出错。
 */
static int win_result(void)
{
	int i=inb_p(HD_STATUS);	/* 读状态信息 */

	if ((i & (BUSY_STAT | READY_STAT | WRERR_STAT | SEEK_STAT | ERR_STAT))
		== (READY_STAT | SEEK_STAT))
		return(0); /* ok */
	if (i&1) i=inb(HD_ERROR);	/* 若 ERR_STAT 置位，读错误寄存器 */
	return (1);
}

/**
 * hd_out - 向硬盘控制器发出命令
 * @drive: 驱动器号 0/1
 * @nsect: 读写扇区数
 * @sect: 起始扇区号
 * @head: 磁头号
 * @cyl: 柱面号
 * @cmd: 命令码（见控制器命令表）
 * @intr_addr: 硬盘中断处理时将调用的 C 处理函数指针
 *
 * 先检查参数和控制器就绪状态，然后设置 do_hd 指针，最后向 0x1f0-0x1f7 端口
 * 依次写入 7 个参数：写预补偿、扇区数、起始扇区、柱面低 8 位、柱面高 8 位、
 * 驱动器/磁头、命令码。
 */
static void hd_out(unsigned int drive,unsigned int nsect,unsigned int sect,
		unsigned int head,unsigned int cyl,unsigned int cmd,
		void (*intr_addr)(void))
{
	register int port asm("dx");	/* 定义局部寄存器变量，并指定使用 dx 寄存器 */

	/* 先对参数做有效性检查：驱动器号大于 1 或磁头号大于 15 则出错死机。 */
	if (drive>1 || head>15)
		panic("Trying to write bad sector");
	if (!controller_ready())
		panic("HD controller not ready");	/* 控制器超时未就绪则死机 */
	/* 设置硬盘中断发生时将调用的 C 处理函数指针 do_hd。 */
	do_hd = intr_addr;
	/* 向控制寄存器 0x3f6 写入控制字节，以建立相应的硬盘控制方式。 */
	outb_p(hd_info[drive].ctl,HD_CMD);
	port=HD_DATA;	/* 令 dx 指向数据寄存器端口 0x1f0 */
	outb_p(hd_info[drive].wpcom>>2,++port);	/* 写预补偿起始柱面，需除以 4 */
	outb_p(nsect,++port);	/* 读写扇区数 */
	outb_p(sect,++port);	/* 起始扇区号 */
	outb_p(cyl,++port);		/* 柱面号低 8 位 */
	outb_p(cyl>>8,++port);	/* 柱面号高 8 位 */
	outb_p(0xA0|(drive<<4)|head,++port);	/* 驱动器号与磁头号 */
	outb(cmd,++port);		/* 命令码 */
}

/**
 * drive_busy - 检测硬盘是否忙
 *
 * 循环读取主状态寄存器 HD_STATUS，等待就绪位置位且忙标志清除；然后再读一次
 * 状态，检查就绪位和寻道结束位。若就绪或寻道结束位仍无效，说明等待超时。
 *
 * Return: 0 表示硬盘不忙，1 表示超时出错。
 */
static int drive_busy(void)
{
	unsigned int i;

	/* 循环等待控制器进入就绪状态（READY=1、BUSY=0）。 */
	for (i = 0; i < 10000; i++)
		if (READY_STAT == (inb_p(HD_STATUS) & (BUSY_STAT|READY_STAT)))
			break;
	i = inb(HD_STATUS);	/* 再读一次主状态寄存器 */
	i &= BUSY_STAT | READY_STAT | SEEK_STAT;
	/* 若只有忙位或就绪位或寻道结束位，表示硬盘不忙，返回 0。 */
	if (i == READY_STAT | SEEK_STAT)
		return(0);
	printk("HD controller times out\n\r");	/* 等待超时则显示信息 */
	return(1);
}

/**
 * reset_controller - 复位硬盘控制器
 *
 * 先向控制寄存器 HD_CMD(0x3f6) 写 4 发出复位命令，然后延时让控制器执行复位；
 * 再写入正确的控制字节（清除复位位、保留低 4 位控制信息），用 drive_busy() 等待
 * 其就绪；最后读错误寄存器，若不等于 1（表示无错误），则显示复位失败信息。
 */
static void reset_controller(void)
{
	int	i;

	outb(4,HD_CMD);	/* 向控制器发复位命令 */
	for(i = 0; i < 100; i++) nop();	/* 等待一小段时间，让复位操作完成 */
	outb(hd_info[0].ctl & 0x0f ,HD_CMD);	/* 发正常控制字节，禁止复位 */
	if (drive_busy())
		printk("HD-controller still busy\n\r");	/* 仍忙则显示警告 */
	if ((i = inb(HD_ERROR)) != 1)
		printk("HD-controller reset failed: %02x\n\r",i);	/* 复位失败则显示出错码 */
}

/**
 * reset_hd - 复位编号为 nr 的硬盘
 * @nr: 要复位的硬盘号
 *
 * 先复位控制器，再向该硬盘发 WIN_SPECIFY（指定参数）命令，其中扇区数为
 * 每磁道扇区数，磁头号为 head-1，中断回调为 recal_intr()。
 */
static void reset_hd(int nr)
{
	reset_controller();
	hd_out(nr,hd_info[nr].sect,hd_info[nr].sect,hd_info[nr].head-1,
		hd_info[nr].cyl,WIN_SPECIFY,&recal_intr);
}

/**
 * unexpected_hd_interrupt - 意外的硬盘中断处理函数
 *
 * 当发生硬盘中断但没有对应的 C 处理函数（do_hd 为 NULL）时，汇编级中断过程
 * 会调用此函数，仅打印一条提示信息。
 */
void unexpected_hd_interrupt(void)
{
	printk("Unexpected HD interrupt\n\r");
}

/**
 * bad_rw_intr - 读写硬盘出错时的处理函数
 *
 * 每次出错将当前请求的 errors 计数加 1；若达到 MAX_ERRORS(7) 则结束该请求（失败）；
 * 若出错次数超过 MAX_ERRORS/2(3)，则置 reset 标志，让 do_hd_request() 先复位
 * 硬盘控制器再重试。
 */
static void bad_rw_intr(void)
{
	if (++CURRENT->errors >= MAX_ERRORS)
		end_request(0);	/* 出错次数已达上限，结束当前请求并标记失败 */
	if (CURRENT->errors > MAX_ERRORS/2)
		reset = 1;	/* 出错较多，需要复位控制器 */
}

/**
 * read_intr - 读盘操作中断处理函数
 *
 * 该函数在硬盘读命令完成后由中断过程调用。先检查命令执行状态；若出错，调用
 * bad_rw_intr() 处理，然后继续处理请求队列中的下一个请求。若本次读扇区成功，
 * 则从数据端口读入 1 个扇区（256 字，即 512 字节）到当前请求的缓冲区，清除出错
 * 计数，调整缓冲区指针和扇区号；若还有扇区未读完，则把 do_hd 重新指向本函数并
 * 返回，等待下一次中断继续读。若全部读完，则调用 end_request(1) 结束请求。
 */
static void read_intr(void)
{
	if (win_result()) {		/* 若控制器忙、读写出错或命令执行出错 */
		bad_rw_intr();		/* 进行读盘错误处理 */
		do_hd_request();	/* 继续处理当前请求所需的复位等处理 */
		return;
	}
	/* 若读命令没有出错，则从数据端口读 1 个扇区的数据到请求缓冲区。 */
	port_read(HD_DATA,CURRENT->buffer,256);	/* 读数据到请求项缓冲区 */
	CURRENT->errors = 0;	/* 清出错计数 */
	CURRENT->buffer += 512;	/* 调整缓冲区指针，指向新的空闲区 */
	CURRENT->sector++;		/* 起始扇区号加 1 */
	/* 若所需读取的扇区数尚未减到 0，说明还有数据要读：
	 * 把 do_hd 指向本函数，等待硬盘读完下一个扇区后再次产生中断并调用本函数。 */
	if (--CURRENT->nr_sectors) {
		do_hd = &read_intr;
		return;
	}
	/* 执行到这里，说明本次请求的所有扇区数据都已读完。
	 * 调用 end_request(1) 结束当前请求（数据已更新），再调用 do_hd_request() 处理其他硬盘请求。 */
	end_request(1);		/* 数据已更新标志置位 */
	do_hd_request();	/* 继续处理硬盘请求队列 */
}

/**
 * write_intr - 写盘操作中断处理函数
 *
 * 该函数在硬盘写命令完成后由中断过程调用。处理过程与 read_intr() 类似：先检查
 * 命令执行状态；若出错，调用 bad_rw_intr() 处理错误，然后继续处理请求队列。若
 * 当前扇区写成功且还有扇区要写，则调整扇区号和缓冲区指针，把 do_hd 指向本函数，
 * 并向数据端口写下一个扇区的 256 个字；若全部写完，则结束请求并继续处理队列。
 */
static void write_intr(void)
{
	if (win_result()) {		/* 若控制器返回错误信息 */
		bad_rw_intr();		/* 先进行写盘错误处理 */
		do_hd_request();	/* 继续处理当前请求所需的复位等处理 */
		return;
	}
	/* 本次写一个扇区成功，若还有扇区要写，则继续写下一个扇区。 */
	if (--CURRENT->nr_sectors) {
		CURRENT->sector++;		/* 当前请求起始扇区号加 1 */
		CURRENT->buffer += 512;	/* 调整缓冲区指针，指向下一个要写的扇区数据 */
		do_hd = &write_intr;	/* 设置中断处理函数为 write_intr */
		port_write(HD_DATA,CURRENT->buffer,256);	/* 向数据端口写 256 字 */
		return;
	}
	/* 所有扇区已写完，结束当前请求并继续处理硬盘请求队列。 */
	end_request(1);		/* 处理请求结束事务 */
	do_hd_request();	/* 继续处理其他硬盘请求 */
}

/**
 * recal_intr - 硬盘重新校正（复位寻道）中断处理函数
 *
 * 该函数在硬盘执行 WIN_RESTORE 或 WIN_SPECIFY 命令后被调用。若命令执行出错，
 * 调用 bad_rw_intr() 处理；然后调用 do_hd_request() 继续处理当前请求队列。
 */
static void recal_intr(void)
{
	if (win_result())
		bad_rw_intr();	/* 若返回出错，进行相应处理 */
	do_hd_request();	/* 继续处理硬盘请求 */
}

/**
 * do_hd_request - 执行硬盘读写请求处理
 *
 * 该函数根据当前请求中的设备号和起始扇区号，计算出对应硬盘上的柱面号、当前
 * 磁道上的扇区号和磁头号，然后根据请求中的命令（READ/WRITE）向硬盘控制器发出
 * 相应的读写命令。若复位标志或重新校正标志置位，则先执行复位或重新校正操作，
 * 再继续处理请求。当读写操作完成引发的中断处理过程中仍有请求需要处理时，
 * 也会调用本函数。
 */
void do_hd_request(void)
{
	int i,r;
	unsigned int block,dev;
	unsigned int sec,head,cyl;
	unsigned int nsect;

	INIT_REQUEST;	/* 检查当前请求的合法性 */
	dev = MINOR(CURRENT->dev);	/* 取次设备号，即硬盘上的分区号 */
	block = CURRENT->sector;	/* 请求的起始扇区号 */
	/* 检查次设备号和请求扇区号的合法性：
	 * 若分区号越界，或请求扇区号超过该分区总扇区数减 2，则结束当前请求并转去处理下一个请求。
	 * 一次请求最多读写 2 个扇区（1024 字节），因此扇区号不能大于分区总扇区数减 2。 */
	if (dev >= 5*NR_HD || block+2 > hd[dev].nr_sects) {
		end_request(0);
		goto repeat;	/* 该标号在 INIT_REQUEST 宏中定义 */
	}
	/* 加上分区在硬盘上的起始扇区号，得到请求在整个硬盘上的绝对扇区号。 */
	block += hd[dev].start_sect;
	dev /= 5;	/* 此时 dev 表示硬盘号：0（第 1 块）或 1（第 2 块） */
	/* 根据绝对扇区号计算当前磁道上的扇区号、柱面号和磁头号：
	 * 第一次 divl 用绝对扇区号除以每磁道扇区数，商为总磁道数，余数为当前磁道上的扇区号；
	 * 第二次 divl 用总磁道数除以磁头数，商为柱面号，余数为磁头号。 */
	__asm__("divl %4":"=a" (block),"=d" (sec):"0" (block),"1" (0),
		"r" (hd_info[dev].sect));
	__asm__("divl %4":"=a" (cyl),"=d" (head):"0" (block),"1" (0),
		"r" (hd_info[dev].head));
	sec++;	/* 扇区号从 1 开始，因此把余数加 1 */
	nsect = CURRENT->nr_sectors;	/* 本次要读写的扇区数 */
	/* 若复位标志置位，则先复位硬盘和控制器，并设置重新校正标志，然后返回。
	 * reset_hd() 会向控制器发复位（重新校正）命令 WIN_SPECIFY。 */
	if (reset) {
		reset = 0;
		recalibrate = 1;
		reset_hd(CURRENT_DEV);
		return;
	}
	/* 若重新校正标志置位，则先清除标志，再向硬盘发 WIN_RESTORE 命令，
	 * 让磁头移动到 0 道；完成后由 recal_intr() 继续处理请求。 */
	if (recalibrate) {
		recalibrate = 0;
		hd_out(dev,hd_info[CURRENT_DEV].sect,0,0,0,
			WIN_RESTORE,&recal_intr);
		return;
	}	
	/* 以上两个标志都未置位，则根据请求命令向硬盘控制器发读写命令。 */
	if (CURRENT->cmd == WRITE) {
		/* 发写扇区命令：中断回调为 write_intr()。 */
		hd_out(dev,nsect,sec,head,cyl,WIN_WRITE,&write_intr);
		/* 写命令发出后，循环检测状态寄存器的 DRQ（数据请求）标志，
		 * 等待控制器准备好接收数据；最多循环 3000 次。 */
		for(i=0 ; i<3000 && !(r=inb_p(HD_STATUS)&DRQ_STAT) ; i++)
			/* nothing */ ;
		/* 若超时 DRQ 仍未置位，说明命令执行失败，进行错误处理并转去处理下一个请求。 */
		if (!r) {
			bad_rw_intr();
			goto repeat;	/* 该标号在 blk.h 文件最后定义 */
		}
		/* 向数据端口写入 1 个扇区（256 字）的数据。 */
		port_write(HD_DATA,CURRENT->buffer,256);
	} else if (CURRENT->cmd == READ) {
		/* 发读扇区命令：中断回调为 read_intr()。 */
		hd_out(dev,nsect,sec,head,cyl,WIN_READ,&read_intr);
	} else
		panic("unknown hd-command");	/* 不认识的命令则死机 */
}

/**
 * hd_init - 硬盘初始化
 *
 * 把硬盘请求处理函数 do_hd_request() 填入 blk_dev[3] 的 request_fn 字段；
 * 设置硬盘中断门，使 0x2e 号中断（对应 8259A 从片 IR6，即 IRQ14）调用
 * hd_interrupt()；然后清除主 8259A 的 IRQ2 屏蔽位（从片级联到主片 IRQ2）和
 * 从片 8259A 的 IRQ14 屏蔽位，允许硬盘中断。
 */
void hd_init(void)
{
	blk_dev[MAJOR_NR].request_fn = DEVICE_REQUEST;	/* 即 do_hd_request() */
	set_intr_gate(0x2E,&hd_interrupt);	/* 设置硬盘中断门 */
	outb_p(inb_p(0x21)&0xfb,0x21);	/* 清除主 8259A 的 IRQ2 屏蔽位（从片级联） */
	outb(inb_p(0xA1)&0xbf,0xA1);		/* 清除从 8259A 的 IRQ14 屏蔽位（硬盘中断） */
}
