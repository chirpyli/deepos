/*
 *  linux/kernel/chr_drv/tty_ioctl.c
 *
 *  (C) 1991  Linus Torvalds
 */
/*
 * 本文件实现字符设备的 I/O 控制接口 tty_ioctl()，供 fs/ioctl.c 中的 sys_ioctl() 调用。
 * 主要功能是在用户缓冲区与内核 tty_struct 之间读写 termios/termio 设置，
 * 并在设置波特率时重新编程 UART 的波特率因子寄存器。
 */

#include <errno.h>	/* 错误码头文件，定义 EINVAL 等 */
#include <termios.h>	/* 终端属性头文件，定义 termios/termio 结构和控制标志 */

#include <linux/sched.h>	/* 调度头文件，使用 current、panic 等 */
#include <linux/kernel.h>	/* 内核头文件 */
#include <linux/tty.h>		/* tty 头文件，定义 tty_struct、tty_table 和队列宏 */

#include <asm/io.h>		/* I/O 端口读写函数 */
#include <asm/segment.h>	/* 用户空间与内核空间之间的数据传送函数 */
#include <asm/system.h>		/* cli()、sti() 等宏 */

/* 波特率因子表：下标对应 c_cflag 中的 CBAUD 编码。
 * 例如 2400 bps 对应下标 3、因子 48（0x30）；表中数值为 1.8432MHz/(16*波特率)。 */
static unsigned short quotient[] = {
	0, 2304, 1536, 1047, 857,
	768, 576, 384, 192, 96,
	64, 48, 24, 12, 6, 3
};

/**
 * change_speed - 按 tty 的 termios 设置修改串行口波特率
 * @tty: 指向目标 tty_struct
 *
 * 串口的 read_q.data 保存 I/O 端口基址；控制台该项为 0，直接返回。否则取
 * CBAUD 编码对应的波特率因子，置 LCR 的 DLAB 位后写波特率因子寄存器，再清 DLAB。
 */
static void change_speed(struct tty_struct * tty)
{
	unsigned short port,quot;

	/* 串口的 read_q.data 保存 I/O 端口基址；控制台该项为 0，无需设置。 */
	if (!(port = tty->read_q.data))
		return;
	/* 取 CBAUD 编码对应的波特率因子。 */
	quot = quotient[tty->termios.c_cflag & CBAUD];
	cli();
	/* 置 LCR 的 DLAB 位，使 port 和 port+1 变为波特率因子寄存器。 */
	outb_p(0x80,port+3);		/* set DLAB */
	/* 写波特率因子低字节。 */
	outb_p(quot & 0xff,port);	/* LS of divisor */
	/* 写波特率因子高字节。 */
	outb_p(quot >> 8,port+1);	/* MS of divisor */
	/* 清 DLAB，恢复正常寄存器寻址。 */
	outb(0x03,port+3);		/* reset DLAB */
	sti();
}

/**
 * flush - 清空指定队列
 * @queue: 指向要清空的 tty_queue
 *
 * 令写指针 head 等于读指针 tail，即可丢弃队列中所有字符。
 */
static void flush(struct tty_queue * queue)
{
	cli();
	queue->head = queue->tail;
	sti();
}

/**
 * wait_until_sent - 等待队列中的字符全部发出
 * @tty: 指向目标 tty_struct
 *
 * 本版本尚未实现，为空操作。
 */
static void wait_until_sent(struct tty_struct * tty)
{
	/* do nothing - not implemented */
}

/**
 * send_break - 发送 BREAK 信号
 * @tty: 指向目标 tty_struct
 *
 * 本版本尚未实现，为空操作。
 */
static void send_break(struct tty_struct * tty)
{
	/* do nothing - not implemented */
}

/**
 * get_termios - 把 tty 中的 termios 结构复制到用户空间
 * @tty: 指向源 tty_struct
 * @termios: 指向用户空间的目标 termios 结构
 *
 * 先检查用户空间缓冲区范围是否可写，再把 tty->termios 逐字节复制到用户空间。
 *
 * Return: 始终返回 0。
 */
static int get_termios(struct tty_struct * tty, struct termios * termios)
{
	int i;

	/* 先检查用户空间缓冲区范围是否可写。 */
	verify_area(termios, sizeof (*termios));
	for (i=0 ; i< (sizeof (*termios)) ; i++)
		put_fs_byte( ((char *)&tty->termios)[i] , i+(char *)termios );
	return 0;
}

/**
 * set_termios - 把用户空间的 termios 结构复制到 tty
 * @tty: 指向目标 tty_struct
 * @termios: 指向用户空间的源 termios 结构
 *
 * 把用户空间的 termios 逐字节复制到 tty->termios，并调用 change_speed() 根据
 * 可能改变的波特率位重新设置 UART。
 *
 * Return: 始终返回 0。
 */
static int set_termios(struct tty_struct * tty, struct termios * termios)
{
	int i;

	for (i=0 ; i< (sizeof (*termios)) ; i++)
		((char *)&tty->termios)[i]=get_fs_byte(i+(char *)termios);
	/* 用户可能改了 c_cflag 中的波特率位，需要重新设置 UART。 */
	change_speed(tty);
	return 0;
}

/**
 * get_termio - 读取传统的 termio 设置
 * @tty: 指向源 tty_struct
 * @termio: 指向用户空间的目标 termio 结构
 *
 * 先把 termios 中较宽的标志字段（unsigned long）逐项转换为 termio 的短字段
 * （unsigned short），控制字符数组直接复制，再按字节把临时 termio 复制到用户空间。
 *
 * Return: 始终返回 0。
 */
static int get_termio(struct tty_struct * tty, struct termio * termio)
{
	int i;
	struct termio tmp_termio;

	/* 检查用户缓冲区可写性。 */
	verify_area(termio, sizeof (*termio));
	/* termios 的标志字段是 unsigned long，termio 中是 unsigned short，逐项赋值转换。 */
	tmp_termio.c_iflag = tty->termios.c_iflag;
	tmp_termio.c_oflag = tty->termios.c_oflag;
	tmp_termio.c_cflag = tty->termios.c_cflag;
	tmp_termio.c_lflag = tty->termios.c_lflag;
	tmp_termio.c_line = tty->termios.c_line;
	/* 控制字符数组两项一致，直接复制 NCC 个元素。 */
	for(i=0 ; i < NCC ; i++)
		tmp_termio.c_cc[i] = tty->termios.c_cc[i];
	/* 最后按字节把临时 termio 复制到用户缓冲区。 */
	for (i=0 ; i< (sizeof (*termio)) ; i++)
		put_fs_byte( ((char *)&tmp_termio)[i] , i+(char *)termio );
	return 0;
}

/*
 * This only works as the 386 is low-byt-first
 */
/**
 * set_termio - 设置传统 termio
 * @tty: 指向目标 tty_struct
 * @termio: 指向用户空间的源 termio 结构
 *
 * 先把用户空间的 termio 按字节读到内核临时结构。利用 386 小端序，把 termio 的
 * 短标志字段写入 termios 的低 16 位（高 16 位保持不变），控制字符数组直接复制，
 * 最后调用 change_speed() 重新编程 UART 波特率。
 *
 * Return: 始终返回 0。
 */
static int set_termio(struct tty_struct * tty, struct termio * termio)
{
	int i;
	struct termio tmp_termio;

	/* 先把用户空间的 termio 按字节读到内核临时结构。 */
	for (i=0 ; i< (sizeof (*termio)) ; i++)
		((char *)&tmp_termio)[i]=get_fs_byte(i+(char *)termio);
	/* termios 的标志字段是 long，termio 是 short；只写低 16 位，高 16 位保持不变。 */
	*(unsigned short *)&tty->termios.c_iflag = tmp_termio.c_iflag;
	*(unsigned short *)&tty->termios.c_oflag = tmp_termio.c_oflag;
	*(unsigned short *)&tty->termios.c_cflag = tmp_termio.c_cflag;
	*(unsigned short *)&tty->termios.c_lflag = tmp_termio.c_lflag;
	tty->termios.c_line = tmp_termio.c_line;
	/* 控制字符数组直接复制。 */
	for(i=0 ; i < NCC ; i++)
		tty->termios.c_cc[i] = tmp_termio.c_cc[i];
	/* 波特率可能改变，重新编程 UART。 */
	change_speed(tty);
	return 0;
}

/**
 * tty_ioctl - 字符设备 tty 的 ioctl 入口
 * @dev: 设备号
 * @cmd: ioctl 命令码
 * @arg: 命令参数（通常为用户空间指针或整数）
 *
 * 根据设备号找到 tty 结构：主设备号 5 使用当前进程的控制终端号，其他设备
 * 直接从次设备号取得 tty 号。然后按命令读写 termios/termio 设置、刷新队列、
 * 查询/设置前台进程组、查询待处理字符数等；不支持的命令返回 -EINVAL。
 *
 * Return: 成功时按命令返回 0 或读取结果；参数错误或不支持的命令返回 -EINVAL。
 */
int tty_ioctl(int dev, int cmd, int arg)
{
	struct tty_struct * tty;
	/* 主设备号 5 是控制台/终端复用设备，使用当前进程的控制终端号；
	 * 其他设备（串口）直接从次设备号取得 tty 号。 */
	if (MAJOR(dev) == 5) {
		dev=current->tty;
		if (dev<0)
			panic("tty_ioctl: dev<0");
	} else
		dev=MINOR(dev);
	/* 由 tty 号取得对应的 tty_struct。 */
	tty = dev + tty_table;
	switch (cmd) {
		/* 读取 termios 设置。 */
		case TCGETS:
			return get_termios(tty,(struct termios *) arg);
		/* 设置前先清空输入队列，再等待输出发完，最后写入 termios。 */
		case TCSETSF:
			flush(&tty->read_q); /* fallthrough */
		case TCSETSW:
			wait_until_sent(tty); /* fallthrough */
		case TCSETS:
			return set_termios(tty,(struct termios *) arg);
		/* 读取传统 termio 设置。 */
		case TCGETA:
			return get_termio(tty,(struct termio *) arg);
		/* 设置前先清空输入队列，再等待输出发完，最后写入 termio。 */
		case TCSETAF:
			flush(&tty->read_q); /* fallthrough */
		case TCSETAW:
			wait_until_sent(tty); /* fallthrough */
		case TCSETA:
			return set_termio(tty,(struct termio *) arg);
		/* 发送 BREAK：仅在 arg 为 0 时执行，且本版本 send_break 为空实现。 */
		case TCSBRK:
			if (!arg) {
				wait_until_sent(tty);
				send_break(tty);
			}
			return 0;
		/* 流控命令尚未实现。 */
		case TCXONC:
			return -EINVAL; /* not implemented */
		/* 刷新队列：0 清输入，1 清输出，2 两者都清。 */
		case TCFLSH:
			if (arg==0)
				flush(&tty->read_q);
			else if (arg==1)
				flush(&tty->write_q);
			else if (arg==2) {
				flush(&tty->read_q);
				flush(&tty->write_q);
			} else
				return -EINVAL;
			return 0;
		/* 独占/非独占模式、设置控制终端等命令尚未实现。 */
		case TIOCEXCL:
			return -EINVAL; /* not implemented */
		case TIOCNXCL:
			return -EINVAL; /* not implemented */
		case TIOCSCTTY:
			return -EINVAL; /* set controlling term NI */
		/* 读取或设置该 tty 的前台进程组号。 */
		case TIOCGPGRP:
			verify_area((void *) arg,4);
			put_fs_long(tty->pgrp,(unsigned long *) arg);
			return 0;
		case TIOCSPGRP:
			tty->pgrp=get_fs_long((unsigned long *) arg);
			return 0;
		/* 查询输出队列和规范化输入队列中的待处理字符数。 */
		case TIOCOUTQ:
			verify_area((void *) arg,4);
			put_fs_long(CHARS(tty->write_q),(unsigned long *) arg);
			return 0;
		case TIOCINQ:
			verify_area((void *) arg,4);
			put_fs_long(CHARS(tty->secondary),
				(unsigned long *) arg);
			return 0;
		/* 以下终端伪输入、窗口大小、MODEM 控制等命令本版本均不支持。 */
		case TIOCSTI:
			return -EINVAL; /* not implemented */
		case TIOCGWINSZ:
			return -EINVAL; /* not implemented */
		case TIOCSWINSZ:
			return -EINVAL; /* not implemented */
		case TIOCMGET:
			return -EINVAL; /* not implemented */
		case TIOCMBIS:
			return -EINVAL; /* not implemented */
		case TIOCMBIC:
			return -EINVAL; /* not implemented */
		case TIOCMSET:
			return -EINVAL; /* not implemented */
		case TIOCGSOFTCAR:
			return -EINVAL; /* not implemented */
		case TIOCSSOFTCAR:
			return -EINVAL; /* not implemented */
		default:
			return -EINVAL;
	}
}
