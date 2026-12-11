/*
 *  linux/kernel/floppy.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 02.12.91 - Changed to static variables to indicate need for reset
 * and recalibrate. This makes some things easier (output_byte reset
 * checking etc), and means less interrupt jumping in case of errors,
 * so the code is hopefully easier to understand.
 */
/* 1991-12-02：用静态变量表示是否需要复位和重新校正，使出错处理时的中断跳转更少、逻辑更清晰。 */

/*
 * This file is certainly a mess. I've tried my best to get it working,
 * but I don't like programming floppies, and I have only one anyway.
 * Urgel. I should check for more errors, and do more graceful error
 * recovery. Seems there are problems with several drives. I've tried to
 * correct them. No promises. 
 */
/* 作者承认这段软盘驱动代码比较混乱：只做过有限的查错和错误恢复，对多驱动器的支持并不保证。 */

/*
 * As with hd.c, all routines within this file can (and will) be called
 * by interrupts, so extreme caution is needed. A hardware interrupt
 * handler may not sleep, or a kernel panic will happen. Thus I cannot
 * call "floppy-on" directly, but have to set a special timer interrupt
 * etc.
 *
 * Also, I'm not certain this works on more than 1 floppy. Bugs may
 * abund.
 */
/*
 * 与 hd.c 一样，本文件中的例程都可能被中断调用，因此硬件中断处理函数绝不能睡眠，
 * 否则会导致内核崩溃。不能直接调用可能睡眠的 floppy_on()，而要借助定时器延后执行。
 * 作者也不确定代码能否在多个软驱上正确工作。
 */

#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/fdreg.h>
#include <asm/system.h>
#include <asm/io.h>
#include <asm/segment.h>

/* 软盘主设备号为 2；必须先定义 MAJOR_NR 再包含 blk.h。 */
#define MAJOR_NR 2
#include "blk.h"

/* 三个标志分别表示：需要重新校正磁头、需要复位控制器、需要寻道。 */
static int recalibrate = 0;
static int reset = 0;
static int seek = 0;

/* current_DOR 是数字输出寄存器的内核映像：选择驱动器、控制电机和控制器复位。 */
extern unsigned char current_DOR;

/* 立即把一字节 val 输出到端口 port，并用两条 jmp 产生简短延时。 */
#define immoutb_p(val,port) \
__asm__("outb %0,%1\n\tjmp 1f\n1:\tjmp 1f\n1:"::"a" ((char) (val)),"i" (port))

/* 软盘次设备号 = TYPE*4 + DRIVE：高 2 位是软盘类型，低 2 位是驱动器号 A～D。 */
#define TYPE(x) ((x)>>2)
#define DRIVE(x) ((x)&0x03)
/*
 * Note that MAX_ERRORS=8 doesn't imply that we retry every bad read
 * max 8 times - some types of errors increase the errorcount by 2,
 * so we might actually retry only 5-6 times before giving up.
 */
/*
 * 最大出错次数为 8，但并非每个坏扇区都会重试 8 次：某些错误会把 errorcount
 * 增加 2，所以实际可能只重试 5～6 次就放弃。
 */
#define MAX_ERRORS 8

/*
 * globals used by 'result()'
 */
/* result() 读取的 FDC 结果字节最多 7 个，保存在 reply_buffer 中。 */
#define MAX_REPLIES 7
static unsigned char reply_buffer[MAX_REPLIES];
#define ST0 (reply_buffer[0])
#define ST1 (reply_buffer[1])
#define ST2 (reply_buffer[2])
#define ST3 (reply_buffer[3])
/* ST0～ST3 分别是 FDC 返回结果中的状态字节 0～3。 */

/*
 * This struct defines the different floppy types. Unlike minix
 * linux doesn't have a "search for right type"-type, as the code
 * for that is convoluted and weird. I've got enough problems with
 * this driver as it is.
 *
 * The 'stretch' tells if the tracks need to be boubled for some
 * types (ie 360kB diskette in 1.2MB drive etc). Others should
 * be self-explanatory.
 */
/*
 * 定义内核支持的软盘类型。与 MINIX 不同，Linux 0.11 不搜索“正确的类型”，
 * 而是直接由次设备号中的 TYPE 字段索引 floppy_type[]。stretch 表示某些盘
 * （如 1.2MB 驱动器中的 360kB 盘）需要把磁道数加倍。
 *
 * size 是总扇区数，sect 是每磁道扇区数，head 是磁头数，track 是磁道数；
 * gap 是扇区间隙，rate 是数据传输率，spec1 含步进速率和磁头卸载时间。
 */
static struct floppy_struct {
	unsigned int size, sect, head, track, stretch;
	unsigned char gap,rate,spec1;
} floppy_type[] = {
	{    0, 0,0, 0,0,0x00,0x00,0x00 },	/* no testing */
	{  720, 9,2,40,0,0x2A,0x02,0xDF },	/* 360kB PC diskettes */
	{ 2400,15,2,80,0,0x1B,0x00,0xDF },	/* 1.2 MB AT-diskettes */
	{  720, 9,2,40,1,0x2A,0x02,0xDF },	/* 360kB in 720kB drive */
	{ 1440, 9,2,80,0,0x2A,0x02,0xDF },	/* 3.5" 720kB diskette */
	{  720, 9,2,40,1,0x23,0x01,0xDF },	/* 360kB in 1.2MB drive */
	{ 1440, 9,2,80,0,0x23,0x01,0xDF },	/* 720kB in 1.2MB drive */
	{ 2880,18,2,80,0,0x1B,0x00,0xCF },	/* 1.44MB diskette */
};
/*
 * Rate is 0 for 500kb/s, 2 for 300kbps, 1 for 250kbps
 * Spec1 is 0xSH, where S is stepping rate (F=1ms, E=2ms, D=3ms etc),
 * H is head unload time (1=16ms, 2=32ms, etc)
 *
 * Spec2 is (HLD<<1 | ND), where HLD is head load time (1=2ms, 2=4 ms etc)
 * and ND is set means no DMA. Hardcoded to 6 (HLD=6ms, use DMA).
 */
/*
 * rate：0=500kb/s，2=300kb/s，1=250kb/s。
 * spec1 的格式是 0xSH：S 为步进速率（F=1ms、E=2ms、D=3ms…），H 为磁头卸载时间
 * （1=16ms、2=32ms…）。spec2 的格式是 HLD<<1 | ND，HLD 为磁头加载时间，ND=1
 * 表示不用 DMA；内核把它固定为 6，即加载时间 6ms 且使用 DMA。
 */

/* floppy_interrupt 是 system_call.s 中的软盘中断处理过程入口。 */
extern void floppy_interrupt(void);
/* 8237 DMA 只能在 1MB 以内寻址，缓冲区高于 1MB 时用这块 1KB 临时区中转。 */
extern char tmp_floppy_area[1024];

/*
 * These are global variables, as that's the easiest way to give
 * information to interrupts. They are the data used for the current
 * request.
 */
/*
 * 这些变量保存当前请求的参数。之所以用全局变量，是因为它们要在主流程与
 * 中断处理例程之间传递信息；每个变量都对应下面某一次软盘读写的状态。
 */
static int cur_spec1 = -1;
static int cur_rate = -1;
static struct floppy_struct * floppy = floppy_type;
static unsigned char current_drive = 0;
static unsigned char sector = 0;
static unsigned char head = 0;
static unsigned char track = 0;
static unsigned char seek_track = 0;
static unsigned char current_track = 255;
static unsigned char command = 0;
unsigned char selected = 0;
struct task_struct * wait_on_floppy_select = NULL;
/* cur_spec1/cur_rate 记录已写入控制器的参数；floppy 指向当前软盘类型参数块。 */
/* current_drive/sector/head/track/seek_track/current_track 描述驱动器和 CHS 位置。 */
/* command 是 FD_READ 或 FD_WRITE；selected 表示已选中驱动器；wait_on_floppy_select 是等待选择的队列。 */

/**
 * floppy_deselect - 取消选定软驱
 * @nr: 要取消选定的驱动器号
 *
 * 若 DOR 低 2 位不是 nr 则报警；清除 selected 并唤醒等待选择软驱的进程。
 * 撤销选择后电机可在定时器到期时停止。
 */
void floppy_deselect(unsigned int nr)
{
	if (nr != (current_DOR & 3))
		printk("floppy_deselect: drive not selected\n\r");
	selected = 0;
	wake_up(&wait_on_floppy_select);
}

/*
 * floppy-change is never called from an interrupt, so we can relax a bit
 * here, sleep etc. Note that floppy-on tries to set current_DOR to point
 * to the desired drive, but it will probably not survive the sleep if
 * several floppies are used at the same time: thus the loop.
 */
/**
 * floppy_change - 检测驱动器 nr 中的软盘是否被更换
 * @nr: 要检测的驱动器号
 *
 * 此函数不在中断上下文中，可以睡眠。先启动并选中驱动器；若多个软驱争用 DOR，
 * 则循环等待目标驱动器真正被选中。随后读取数字输入寄存器 FD_DIR 的位 7：
 * 置位表示软盘已被更换。
 *
 * Return: 软盘被更换返回 1，否则返回 0。
 */
int floppy_change(unsigned int nr)
{
repeat:
	/* 启动电机；DOR 可能被其他软驱占用，因此下面要检查并等待选择成功。 */
	floppy_on(nr);
	while ((current_DOR & 3) != nr && selected)
		interruptible_sleep_on(&wait_on_floppy_select);
	if ((current_DOR & 3) != nr)
		goto repeat;
	/* FD_DIR 位 7 为 1 表示磁盘更换信号有效。 */
	if (inb(FD_DIR) & 0x80) {
		floppy_off(nr);
		return 1;
	}
	floppy_off(nr);
	return 0;
}

/* 用 rep movsl 复制一个 1KB 数据块（BLOCK_SIZE/4 个长字）。 */
#define copy_buffer(from,to) \
__asm__("cld ; rep ; movsl" \
	::"c" (BLOCK_SIZE/4),"S" ((long)(from)),"D" ((long)(to)) \
	:"cx","di","si")

/**
 * setup_DMA - 初始化 8237 DMA 控制器的通道 2
 *
 * 供软盘传输一个 1KB 块（两个 512B 扇区）。若请求缓冲区在 1MB 以上，DMA 无法
 * 直接寻址，要改用 1MB 以下的临时区；写操作时还要先把请求缓冲区的数据复制到临时区。
 */
static void setup_DMA(void)
{
	long addr = (long) CURRENT->buffer;

	cli();
	if (addr >= 0x100000) {
		addr = (long) tmp_floppy_area;
		if (command == FD_WRITE)
			copy_buffer(CURRENT->buffer,tmp_floppy_area);
	}
/* 先屏蔽 DMA 通道 2，设置期间不响应请求。 */
/* mask DMA 2 */
	immoutb_p(4|2,10);
/* output command byte. I don't know why, but everyone (minix, */
/* sanches & canton) output this twice, first to 12 then to 11 */
 	__asm__("outb %%al,$12\n\tjmp 1f\n1:\tjmp 1f\n1:\t"
	"outb %%al,$11\n\tjmp 1f\n1:\tjmp 1f\n1:"::
	"a" ((char) ((command == FD_READ)?DMA_READ:DMA_WRITE)));
/* 写入缓冲区地址的低 8 位、次 8 位以及 16～19 位（后者在页寄存器）。 */
/* 8 low bits of addr */
	immoutb_p(addr,4);
	addr >>= 8;
/* bits 8-15 of addr */
	immoutb_p(addr,4);
	addr >>= 8;
/* bits 16-19 of addr */
	immoutb_p(addr,0x81);
/* 写入传输计数 1024-1=0x3ff，分低 8 位和高 8 位两次输出。 */
/* low 8 bits of count-1 (1024-1=0x3ff) */
	immoutb_p(0xff,5);
/* high 8 bits of count-1 */
	immoutb_p(3,5);
/* 开放 DMA 通道 2，然后重新开中断。 */
/* activate DMA 2 */
	immoutb_p(0|2,10);
	sti();
}

/**
 * output_byte - 向 FDC 输出一个字节
 * @byte: 要输出的命令字节或参数字节
 *
 * 发送前必须确认主状态寄存器处于就绪状态且方向为 CPU→FDC；轮询 10000 次仍
 * 不就绪就置复位标志，后续由 do_fd_request() 执行复位流程。
 */
static void output_byte(char byte)
{
	int counter;
	unsigned char status;

	if (reset)
		return;
	for(counter = 0 ; counter < 10000 ; counter++) {
		status = inb_p(FD_STATUS) & (STATUS_READY | STATUS_DIR);
		if (status == STATUS_READY) {
			outb(byte,FD_DATA);
			return;
		}
	}
	/* 超时：标记需要复位，后续由 do_fd_request() 执行复位流程。 */
	reset = 1;
	printk("Unable to send byte to FDC\n\r");
}

/**
 * result - 读取 FDC 的结果阶段数据
 *
 * 最多读 MAX_REPLIES 字节，存入 reply_buffer。若复位标志已置位或轮询超时
 * 则返回 -1。
 *
 * Return: 返回读到的字节数；若复位标志已置位或轮询超时则返回 -1。
 */
static int result(void)
{
	int i = 0, counter, status;

	if (reset)
		return -1;
	for (counter = 0 ; counter < 10000 ; counter++) {
		status = inb_p(FD_STATUS)&(STATUS_DIR|STATUS_READY|STATUS_BUSY);
		if (status == STATUS_READY)
			return i;
		if (status == (STATUS_DIR|STATUS_READY|STATUS_BUSY)) {
			if (i >= MAX_REPLIES)
				break;
			reply_buffer[i++] = inb_p(FD_DATA);
		}
	}
	reset = 1;
	printk("Getstatus times out\n\r");
	return -1;
}

/**
 * bad_flp_intr - 软盘读写出错处理
 *
 * 递增当前请求的错误计数。超过 MAX_ERRORS 就取消选择并以失败结束请求；
 * 超过一半则要求复位 FDC，否则只要求重新校正磁头。
 */
static void bad_flp_intr(void)
{
	CURRENT->errors++;
	if (CURRENT->errors > MAX_ERRORS) {
		floppy_deselect(current_drive);
		end_request(0);
	}
	if (CURRENT->errors > MAX_ERRORS/2)
		reset = 1;
	else
		recalibrate = 1;
}	

/*
 * Ok, this interrupt is called after a DMA read/write has succeeded,
 * so we check the results, and copy any buffers.
 */
/**
 * rw_interrupt - DMA 读/写完成后的中断回调
 *
 * 先读取 FDC 的 7 个结果字节并检查状态。写保护属于不可恢复错误，直接结束请求；
 * 其他错误交给 bad_flp_intr()。若读操作使用了 1MB 以上的缓冲区，还要把临时区
 * 的数据复制回请求缓冲区。最后释放驱动器、结束请求，并继续处理软盘请求队列。
 */
static void rw_interrupt(void)
{
	if (result() != 7 || (ST0 & 0xf8) || (ST1 & 0xbf) || (ST2 & 0x73)) {
	/* ST1 的 0x02 是写保护位：该错误无法通过重试解决。 */
		if (ST1 & 0x02) {
			printk("Drive %d is write protected\n\r",current_drive);
			floppy_deselect(current_drive);
			end_request(0);
		} else
			bad_flp_intr();
		do_fd_request();
		return;
	}
	/* 读操作且目标缓冲区高于 1MB：数据还在临时区，需要复制回请求缓冲区。 */
	if (command == FD_READ && (unsigned long)(CURRENT->buffer) >= 0x100000)
		copy_buffer(tmp_floppy_area,CURRENT->buffer);
	floppy_deselect(current_drive);
	end_request(1);
	do_fd_request();
}

/**
 * setup_rw_floppy - 初始化 DMA 并向 FDC 输出读写命令
 *
 * 向 FDC 输出读写命令及 8 个参数：磁头/驱动器、磁道、磁头、起始扇区、扇区大小、
 * 每磁道扇区数、间隙长度和 N。随后把中断回调设为 rw_interrupt()；若发送过程中
 * 需要复位，则立即转回 do_fd_request()。
 */
inline void setup_rw_floppy(void)
{
	setup_DMA();
	do_floppy = rw_interrupt;
	output_byte(command);
	output_byte(head<<2 | current_drive);
	output_byte(track);
	output_byte(head);
	output_byte(sector);
	output_byte(2);		/* sector size = 512 */
	output_byte(floppy->sect);
	output_byte(floppy->gap);
	output_byte(0xFF);	/* sector size (0xff when n!=0 ?) */
	if (reset)
		do_fd_request();
}

/*
 * This is the routine called after every seek (or recalibrate) interrupt
 * from the floppy controller. Note that the "unexpected interrupt" routine
 * also does a recalibrate, but doesn't come here.
 */
/**
 * seek_interrupt - 寻道或重新校正完成后的中断回调
 *
 * 用 FD_SENSEI 读取中断状态，检查 ST0 是否为寻道结束且当前磁道等于目标磁道；
 * 成功则更新 current_track 并开始真正的读写，失败则按出错次数决定重试或复位。
 */
static void seek_interrupt(void)
{
/* sense drive status */
	output_byte(FD_SENSEI);
	if (result() != 2 || (ST0 & 0xF8) != 0x20 || ST1 != seek_track) {
		bad_flp_intr();
		do_fd_request();
		return;
	}
	current_track = ST1;
	setup_rw_floppy();
}

/*
 * This routine is called when everything should be correctly set up
 * for the transfer (ie floppy motor is on and the correct floppy is
 * selected).
 */
/**
 * transfer - 电机启动且驱动器选中后的传输准备
 *
 * 按需要重新下发 FD_SPECIFY 参数和数据传输率；若无需寻道就直接设置 DMA 并发送
 * 读写命令，否则下发 FD_SEEK 或 FD_RECALIBRATE，把中断回调设为 seek_interrupt()，
 * 由寻道完成中断继续。
 */
static void transfer(void)
{
	if (cur_spec1 != floppy->spec1) {
		cur_spec1 = floppy->spec1;
		output_byte(FD_SPECIFY);
		output_byte(cur_spec1);		/* hut etc */
		output_byte(6);			/* Head load time =6ms, DMA */
	}
	if (cur_rate != floppy->rate)
		outb_p(cur_rate = floppy->rate,FD_DCR);
	if (reset) {
		do_fd_request();
		return;
	}
	if (!seek) {
		setup_rw_floppy();
		return;
	}
	do_floppy = seek_interrupt;
	if (seek_track) {
		output_byte(FD_SEEK);
		output_byte(head<<2 | current_drive);
		output_byte(seek_track);
	} else {
		output_byte(FD_RECALIBRATE);
		output_byte(head<<2 | current_drive);
	}
	if (reset)
		do_fd_request();
}

/*
 * Special case - used after a unexpected interrupt (or reset)
 */
/**
 * recal_interrupt - 重新校正完成后的中断回调
 *
 * 读回 FDC 状态，若异常则要求复位，否则清除 recalibrate 标志；最后重新进入
 * do_fd_request() 处理当前请求。
 */
static void recal_interrupt(void)
{
	output_byte(FD_SENSEI);
	if (result()!=2 || (ST0 & 0xE0) == 0x60)
		reset = 1;
	else
		recalibrate = 0;
	do_fd_request();
}

/**
 * unexpected_floppy_interrupt - 处理意外软盘中断
 *
 * 读取 FDC 状态；若状态异常则要求复位，否则要求重新校正。与 recal_interrupt()
 * 不同，这里不启动下一请求，只设置恢复动作标志。
 */
void unexpected_floppy_interrupt(void)
{
	output_byte(FD_SENSEI);
	if (result()!=2 || (ST0 & 0xE0) == 0x60)
		reset = 1;
	else
		recalibrate = 1;
}

/**
 * recalibrate_floppy - 启动重新校正
 *
 * 清标志并假定磁头在 0 道，设置 recal_interrupt 为中断回调，向 FDC 发送
 * FD_RECALIBRATE 和驱动器号。命令发送失败则转回复位处理。
 */
static void recalibrate_floppy(void)
{
	recalibrate = 0;
	current_track = 0;
	do_floppy = recal_interrupt;
	output_byte(FD_RECALIBRATE);
	output_byte(head<<2 | current_drive);
	if (reset)
		do_fd_request();
}

/**
 * reset_interrupt - FDC 复位完成后的中断回调
 *
 * 先读走复位产生的状态信息，再用 FD_SPECIFY 重新设置驱动器参数，最后回到
 * do_fd_request() 继续请求处理。
 */
static void reset_interrupt(void)
{
	output_byte(FD_SENSEI);
	(void) result();
	output_byte(FD_SPECIFY);
	output_byte(cur_spec1);		/* hut etc */
	output_byte(6);			/* Head load time =6ms, DMA */
	do_fd_request();
}

/*
 * reset is done by pulling bit 2 of DOR low for a while.
 */
/**
 * reset_floppy - 复位 FDC
 *
 * 把 DOR 的位 2（启动/复位控制器）短暂置 0 再恢复，并使能中断。复位会丢失
 * 控制器参数，因此同时清除 cur_spec1/cur_rate 并设置重新校正标志；复位中断
 * 回调 reset_interrupt() 会在中断中重新配置控制器。
 */
static void reset_floppy(void)
{
	int i;

	reset = 0;
	cur_spec1 = -1;
	cur_rate = -1;
	recalibrate = 1;
	printk("Reset-floppy called\n\r");
	cli();
	do_floppy = reset_interrupt;
	outb_p(current_DOR & ~0x04,FD_DOR);
	for (i=0 ; i<100 ; i++)
		__asm__("nop");
	outb(current_DOR,FD_DOR);
	sti();
}

/**
 * floppy_on_interrupt - 电机启动延时到期时的定时器回调
 *
 * 强制让 DOR 选中当前驱动器（不能调用可能睡眠的 floppy_select()）。若需要切换
 * 驱动器，写 DOR 后再延迟 2 个滴答，最后调用 transfer() 开始真正的数据传输准备。
 */
static void floppy_on_interrupt(void)
{
/* We cannot do a floppy-select, as that might sleep. We just force it */
	selected = 1;
	if (current_drive != (current_DOR & 3)) {
		current_DOR &= 0xFC;
		current_DOR |= current_drive;
		outb(current_DOR,FD_DOR);
		add_timer(2,&transfer);
	} else
		transfer();
}

/**
 * do_fd_request - 软盘请求项处理函数，软盘驱动的主入口
 *
 * 先处理复位/重新校正标志；然后用 INIT_REQUEST 取得当前请求，根据次设备号找到
 * 软盘类型参数块，把请求的起始块号换算成 CHS（扇区、磁头、磁道），必要时置寻道
 * 标志，并设置 FD_READ/FD_WRITE 命令。最后利用定时器等待电机达到正常转速，再由
 * floppy_on_interrupt() 启动传输。
 */
void do_fd_request(void)
{
	unsigned int block;

	seek = 0;
	if (reset) {
		reset_floppy();
		return;
	}
	if (recalibrate) {
		recalibrate_floppy();
		return;
	}
	/* 检查当前请求合法性；没有请求时宏会直接返回。 */
	INIT_REQUEST;
	/* 次设备号的高 2 位是软盘类型，用它索引 floppy_type[]。 */
	floppy = (MINOR(CURRENT->dev)>>2) + floppy_type;
	/* 驱动器变化后必须先寻道。 */
	if (current_drive != CURRENT_DEV)
		seek = 1;
	current_drive = CURRENT_DEV;
	/* 一个逻辑块占两个扇区，越界请求直接失败。 */
	block = CURRENT->sector;
	if (block+2 > floppy->size) {
		end_request(0);
		goto repeat;
	}
	/* 把线性块号换算成 CHS：扇区号、磁头号、磁道号；磁盘扇区从 1 开始计数。 */
	sector = block % floppy->sect;
	block /= floppy->sect;
	head = block % floppy->head;
	track = block / floppy->head;
	/* stretch 用于某些盘型把磁道数加倍；目标道不同于当前道时需要寻道。 */
	seek_track = track << floppy->stretch;
	if (seek_track != current_track)
		seek = 1;
	sector++;
	/* 根据请求命令选择 FDC 的读/写命令码。 */
	if (CURRENT->cmd == READ)
		command = FD_READ;
	else if (CURRENT->cmd == WRITE)
		command = FD_WRITE;
	else
		panic("do_fd_request: unknown command");
	/* 等待电机达到正常转速后再启动传输，避免中断上下文中睡眠。 */
	add_timer(ticks_to_floppy_on(current_drive),&floppy_on_interrupt);
}

/**
 * floppy_init - 初始化软盘驱动
 *
 * 登记请求处理函数 do_fd_request()，设置 int 0x26 陷阱门指向 system_call.s 中的
 * floppy_interrupt，并清除 8259A 的 IRQ6 屏蔽位，使 FDC 能够发出中断请求。
 */
void floppy_init(void)
{
	blk_dev[MAJOR_NR].request_fn = DEVICE_REQUEST;
	set_trap_gate(0x26,&floppy_interrupt);
	/* 清除 8259A 主片屏蔽寄存器的位 6，开放软盘中断 IRQ6。 */
	outb(inb_p(0x21)&~0x40,0x21);
}
