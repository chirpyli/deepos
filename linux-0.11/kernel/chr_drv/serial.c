/*
 *  linux/kernel/serial.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *	serial.c
 *
 * This module implements the rs232 io functions
 *	void rs_write(struct tty_struct * queue);
 *	void rs_init(void);
 * and all interrupts pertaining to serial IO.
 */
/*
 * 本模块实现系统串行口的初始化：rs_init() 设置 UART 参数并登记两个串口的中断门，
 * rs_write() 在 tty 写队列非空时打开发送保持寄存器空中断。实际的收发处理在 rs_io.s 中完成。
 */

#include <linux/tty.h>	/* tty 头文件，定义 tty_struct、串口相关参数和缓冲队列 */
#include <linux/sched.h>	/* 调度头文件，定义任务结构、当前任务等 */
#include <asm/system.h>	/* 系统头文件，定义中断门设置等内联汇编宏 */
#include <asm/io.h>	/* I/O 头文件，定义端口读写内联函数 */

/* 写队列唤醒阈值：TTY_BUF_SIZE/4；当前版本代码中未直接使用该宏。 */
#define WAKEUP_CHARS (TTY_BUF_SIZE/4)

extern void rs1_interrupt(void);	/* 串口 1 的中断处理过程（rs_io.s） */
extern void rs2_interrupt(void);	/* 串口 2 的中断处理过程（rs_io.s） */

/**
 * init - 初始化指定端口的 UART
 * @port: UART 的 I/O 端口基址
 *
 * 设置波特率 2400、8 位数据、无校验、1 位停止位：先置 LCR 的 DLAB 位写波特率
 * 因子 0x30（48），再清 DLAB 并设置 MODEM 控制寄存器（DTR/RTS/OUT2），
 * 最后允许除发送外的所有中断并读一次数据端口清除残留状态。
 */
static void init(int port)
{
	/* 先置线路控制寄存器 LCR 的 DLAB 位，才能访问波特率因子寄存器。 */
	outb_p(0x80,port+3);	/* set DLAB of line control reg */
	/* 波特率因子低字节 0x30（48），对应 2400 bps。 */
	outb_p(0x30,port);	/* LS of divisor (48 -> 2400 bps */
	/* 波特率因子高字节为 0。 */
	outb_p(0x00,port+1);	/* MS of divisor */
	/* 清 DLAB，使 port、port+1 恢复为数据/中断允许寄存器。 */
	outb_p(0x03,port+3);	/* reset DLAB */
	/* 设置 MODEM 控制寄存器：DTR、RTS 和 OUT2 有效，OUT2 用于把中断送到 8259A。 */
	outb_p(0x0b,port+4);	/* set DTR,RTS, OUT_2 */
	/* 允许 MODEM 状态、线路状态和接收到数据中断，暂不允许发送中断。 */
	outb_p(0x0d,port+1);	/* enable all intrs but writes */
	/* 读一次数据端口，清除可能残留的接收状态。 */
	(void)inb(port);	/* read data port to reset things (?) */
}

/**
 * rs_init - 初始化两个串行口
 *
 * 为串口 1（IRQ4，向量 0x24）和串口 2（IRQ3，向量 0x23）登记中断门，
 * 调用 init() 设置各自的 UART，并从 tty_table 的读队列 data 字段取得端口基址；
 * 最后清除 8259A 屏蔽寄存器中的 bit3、bit4，允许 IRQ3、IRQ4 中断。
 */
void rs_init(void)
{
	/* 串口 1 对应 IRQ4，中断向量 0x24。 */
	set_intr_gate(0x24,rs1_interrupt);
	/* 串口 2 对应 IRQ3，中断向量 0x23。 */
	set_intr_gate(0x23,rs2_interrupt);
	/* tty_table[1] 的读队列 data 字段保存串口 1 的 I/O 端口基址 0x3f8。 */
	init(tty_table[1].read_q.data);
	/* tty_table[2] 的读队列 data 字段保存串口 2 的 I/O 端口基址 0x2f8。 */
	init(tty_table[2].read_q.data);
	/* 清除 8259A 屏蔽寄存器 0x21 的 bit3、bit4，允许 IRQ3、IRQ4 中断。 */
	outb(inb_p(0x21)&0xE7,0x21);
}

/*
 * This routine gets called when tty_write has put something into
 * the write_queue. It must check wheter the queue is empty, and
 * set the interrupt register accordingly
 *
 *	void _rs_write(struct tty_struct * tty);
 */
/**
 * rs_write - 打开发送中断，启动串口数据发送
 * @tty: 指向对应串口的 tty_struct
 *
 * tty_write 把数据放入写队列后会调用本函数。它只负责打开 UART 的发送中断，
 * 真正的字符发送由 rs_io.s 中的 write_char 完成；队列空时不再允许发送中断。
 */
void rs_write(struct tty_struct * tty)
{
	/* 关中断，避免测试队列与设置中断允许寄存器之间被打断。 */
	cli();
	/* 写队列非空时，置 IER 的 bit1，打开发送保持寄存器空中断；
	 * 随后 rs_io.s 会在该中断中逐字符从 write_q 取出并发送。 */
	if (!EMPTY(tty->write_q))
		outb(inb_p(tty->write_q.data+1)|0x02,tty->write_q.data+1);
	/* 开中断。 */
	sti();
}
