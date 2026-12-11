/*
 *  linux/kernel/tty_io.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 'tty_io.c' gives an orthogonal feeling to tty's, be they consoles
 * or rs-channels. It also implements echoing, cooked mode etc.
 *
 * Kill-line thanks to John T Kohl.
 */
/*
 * 本文件给出 tty 设备的统一上层接口：控制台和串口共用 tty_read()/tty_write()，
 * 并在 do_tty_interrupt() 中调用 copy_to_cooked() 完成输入字符的规范化处理。
 */
#include <ctype.h>	/* 字符分类与大小写转换宏 */
#include <errno.h>	/* 错误码定义 */
#include <signal.h>	/* 信号常量定义 */

/* 下列宏给出各信号在信号位图中的掩码。 */
#define ALRMMASK (1<<(SIGALRM-1))	/* 闹钟信号 SIGALRM */
#define KILLMASK (1<<(SIGKILL-1))	/* 终止信号 SIGKILL */
#define INTMASK (1<<(SIGINT-1))	/* 终端中断信号 SIGINT */
#define QUITMASK (1<<(SIGQUIT-1))	/* 终端退出信号 SIGQUIT */
#define TSTPMASK (1<<(SIGTSTP-1))	/* 终端停止信号 SIGTSTP */

#include <linux/sched.h>	/* 调度头文件，定义任务结构和当前进程 */
#include <linux/tty.h>		/* tty 头文件，定义队列结构和操作宏 */
#include <asm/segment.h>	/* 用户空间数据读写函数 */
#include <asm/system.h>		/* cli()、sti() 等宏 */

/* 分别测试 termios 中本地、输入、输出三个模式标志集合中的某一位。 */
#define _L_FLAG(tty,f)	((tty)->termios.c_lflag & f)
#define _I_FLAG(tty,f)	((tty)->termios.c_iflag & f)
#define _O_FLAG(tty,f)	((tty)->termios.c_oflag & f)

/* 以下宏封装常用的本地模式标志判断。 */
#define L_CANON(tty)	_L_FLAG((tty),ICANON)	/* 规范（行）模式 */
#define L_ISIG(tty)	_L_FLAG((tty),ISIG)	/* 键盘信号产生 */
#define L_ECHO(tty)	_L_FLAG((tty),ECHO)	/* 回显输入字符 */
#define L_ECHOE(tty)	_L_FLAG((tty),ECHOE)	/* 规范模式下回显擦除操作 */
#define L_ECHOK(tty)	_L_FLAG((tty),ECHOK)	/* 规范模式下回显 Kill 行操作 */
#define L_ECHOCTL(tty)	_L_FLAG((tty),ECHOCTL)	/* 以 ^X 形式回显控制字符 */
#define L_ECHOKE(tty)	_L_FLAG((tty),ECHOKE)	/* 规范模式下回显 Kill 行并换行 */

/* 以下宏封装常用的输入模式标志判断。 */
#define I_UCLC(tty)	_I_FLAG((tty),IUCLC)	/* 大写转换为小写 */
#define I_NLCR(tty)	_I_FLAG((tty),INLCR)	/* 换行转换为回车 */
#define I_CRNL(tty)	_I_FLAG((tty),ICRNL)	/* 回车转换为换行 */
#define I_NOCR(tty)	_I_FLAG((tty),IGNCR)	/* 忽略回车 */

/* 以下宏封装常用的输出模式标志判断。 */
#define O_POST(tty)	_O_FLAG((tty),OPOST)	/* 执行输出后处理 */
#define O_NLCR(tty)	_O_FLAG((tty),ONLCR)	/* 换行转换为回车换行 */
#define O_CRNL(tty)	_O_FLAG((tty),OCRNL)	/* 回车转换为换行 */
#define O_NLRET(tty)	_O_FLAG((tty),ONLRET)	/* 换行兼有回车功能 */
#define O_LCUC(tty)	_O_FLAG((tty),OLCUC)	/* 小写转换为大写 */

/* tty 结构数组：三项分别对应控制台、串口 1 和串口 2。 */
struct tty_struct tty_table[] = {
	{
		/* 控制台初始 termios：输入 CR→NL，输出 NL→CRNL，规范模式并回显。 */
		{ICRNL,		/* change incoming CR to NL */
		OPOST|ONLCR,	/* change outgoing NL to CRNL */
		0,
		ISIG | ICANON | ECHO | ECHOCTL | ECHOKE,
		0,		/* console termio */
		INIT_C_CC},
		0,			/* initial pgrp */
		0,			/* initial stopped */
		con_write,
		{0,0,0,0,""},		/* console read-queue */
		{0,0,0,0,""},		/* console write-queue */
		{0,0,0,0,""}		/* console secondary queue */
	},{
		/* 串口 1：不做输入输出转换，2400 bps、8 位数据，写函数为 rs_write。 */
		{0, /* no translation */
		0,  /* no translation */
		B2400 | CS8,
		0,
		0,
		INIT_C_CC},
		0,
		0,
		rs_write,
		{0x3f8,0,0,0,""},		/* rs 1 */
		{0x3f8,0,0,0,""},
		{0,0,0,0,""}
	},{
		/* 串口 2：参数设置与串口 1 相同，端口基址为 0x2f8。 */
		{0, /* no translation */
		0,  /* no translation */
		B2400 | CS8,
		0,
		0,
		INIT_C_CC},
		0,
		0,
		rs_write,
		{0x2f8,0,0,0,""},		/* rs 2 */
		{0x2f8,0,0,0,""},
		{0,0,0,0,""}
	}
};

/*
 * these are the tables used by the machine code handlers.
 * you can implement pseudo-tty's or something by changing
 * them. Currently not done.
 */
/* 供汇编中断程序使用的队列地址表：每项对应一个 tty 的读/写队列。 */
struct tty_queue * table_list[]={
	&tty_table[0].read_q, &tty_table[0].write_q,	/* 控制台读写队列 */
	&tty_table[1].read_q, &tty_table[1].write_q,	/* 串口 1 读写队列 */
	&tty_table[2].read_q, &tty_table[2].write_q	/* 串口 2 读写队列 */
	};

/**
 * tty_init - 初始化 tty 子系统
 *
 * 先调用 rs_init() 初始化串口，再调用 con_init() 初始化控制台。
 */
void tty_init(void)
{
	rs_init();
	con_init();
}

/**
 * tty_intr - 向 tty 的前台进程组发送信号
 * @tty: 指向目标 tty_struct
 * @mask: 要发送的信号在信号位图中的掩码
 *
 * 若 tty 的前台进程组未设置（pgrp 不大于 0）则直接返回；否则扫描任务数组，
 * 给进程组号相同的所有任务置上信号位。
 */
void tty_intr(struct tty_struct * tty, int mask)
{
	int i;

	/* pgrp 不大于 0 表示尚未设置前台进程组，直接返回。 */
	if (tty->pgrp <= 0)
		return;
	/* 扫描任务数组，给进程组号相同的任务置上信号位。 */
	for (i=0;i<NR_TASKS;i++)
		if (task[i] && task[i]->pgrp==tty->pgrp)
			task[i]->signal |= mask;
}

/**
 * sleep_if_empty - 队列为空时睡眠等待
 * @queue: 指向要等待的 tty_queue
 *
 * 队列为空且当前进程未收到信号时，可中断地睡眠，直到有数据或收到信号。
 */
static void sleep_if_empty(struct tty_queue * queue)
{
	cli();
	while (!current->signal && EMPTY(*queue))
		interruptible_sleep_on(&queue->proc_list);
	sti();
}

/**
 * sleep_if_full - 队列已满时睡眠等待
 * @queue: 指向要等待的 tty_queue
 *
 * 队列已满且当前进程未收到信号时睡眠，直到腾出至少 128 字节或收到信号。
 */
static void sleep_if_full(struct tty_queue * queue)
{
	/* 队列未满则无需等待。 */
	if (!FULL(*queue))
		return;
	cli();
	while (!current->signal && LEFT(*queue)<128)
		interruptible_sleep_on(&queue->proc_list);
	sti();
}

/**
 * wait_for_keypress - 等待用户敲键
 *
 * 在控制台的规范化队列（secondary）上睡眠等待。
 */
void wait_for_keypress(void)
{
	sleep_if_empty(&tty_table[0].secondary);
}

/**
 * copy_to_cooked - 把原始输入字符转换为规范化字符
 * @tty: 指向目标 tty_struct
 *
 * 把 read_q 中的原始输入逐字符转换为规范字符放入 secondary 队列：处理 CR/NL
 * 的相互转换与忽略、大小写转换、规范模式下的擦除/删行/流控字符、键盘信号产生、
 * 回显，并统计行数；最后唤醒等待 secondary 队列数据的进程。
 */
void copy_to_cooked(struct tty_struct * tty)
{
	signed char c;

	/* 只要原始队列非空且规范化队列未满，就逐字符转换。 */
	while (!EMPTY(tty->read_q) && !FULL(tty->secondary)) {
		GETCH(tty->read_q,c);
		/* 根据输入模式标志处理 CR(13) 与 NL(10) 的相互转换或忽略。 */
		if (c==13)
			if (I_CRNL(tty))
				c=10;
			else if (I_NOCR(tty))
				continue;
			else ;
		else if (c==10 && I_NLCR(tty))
			c=13;
		/* 若设置 IUCLC，则把大写字母转换为小写。 */
		if (I_UCLC(tty))
			c=tolower(c);
		/* 规范模式下处理擦除、删行以及软件流控字符。 */
		if (L_CANON(tty)) {
			/* 删行字符：丢弃 secondary 中当前行的所有字符。 */
			if (c==KILL_CHAR(tty)) {
				/* deal with killing the input line */
				while(!(EMPTY(tty->secondary) ||
				        (c=LAST(tty->secondary))==10 ||
				        c==EOF_CHAR(tty))) {
					/* 若允许回显，则用 DEL(127) 擦除屏幕上的字符。 */
					if (L_ECHO(tty)) {
						if (c<32)
							PUTCH(127,tty->write_q);
						PUTCH(127,tty->write_q);
						tty->write(tty);
					}
					/* 回退规范化队列的写指针，相当于删除刚放入的字符。 */
					DEC(tty->secondary.head);
				}
				continue;
			}
			/* 擦除字符：只删除刚输入的最后一个字符。 */
			if (c==ERASE_CHAR(tty)) {
				if (EMPTY(tty->secondary) ||
				   (c=LAST(tty->secondary))==10 ||
				   c==EOF_CHAR(tty))
					continue;
				if (L_ECHO(tty)) {
					if (c<32)
						PUTCH(127,tty->write_q);
					PUTCH(127,tty->write_q);
					tty->write(tty);
				}
				DEC(tty->secondary.head);
				continue;
			}
			/* 停止字符（^S）：置停止标志，暂停输出。 */
			if (c==STOP_CHAR(tty)) {
				tty->stopped=1;
				continue;
			}
			/* 启动字符（^Q）：清停止标志，恢复输出。 */
			if (c==START_CHAR(tty)) {
				tty->stopped=0;
				continue;
			}
		}
		/* 若允许由键盘产生信号，则 INTR(^C) 发 SIGINT，QUIT(^\) 发 SIGQUIT。 */
		if (L_ISIG(tty)) {
			if (c==INTR_CHAR(tty)) {
				tty_intr(tty,INTMASK);
				continue;
			}
			if (c==QUIT_CHAR(tty)) {
				tty_intr(tty,QUITMASK);
				continue;
			}
		}
		/* 换行或文件结束字符表示一行结束，累计 secondary 中的行数。 */
		if (c==10 || c==EOF_CHAR(tty))
			tty->secondary.data++;
		/* 回显：换行显示 NL+CR；控制字符按 ^X 形式显示；普通字符原样显示。 */
		if (L_ECHO(tty)) {
			if (c==10) {
				PUTCH(10,tty->write_q);
				PUTCH(13,tty->write_q);
			} else if (c<32) {
				if (L_ECHOCTL(tty)) {
					PUTCH('^',tty->write_q);
					PUTCH(c+64,tty->write_q);
				}
			} else
				PUTCH(c,tty->write_q);
			tty->write(tty);
		}
		/* 把转换后的字符放入规范化队列，供 tty_read 读取。 */
		PUTCH(c,tty->secondary);
	}
	/* 唤醒等待 secondary 队列数据的进程。 */
	wake_up(&tty->secondary.proc_list);
}

/**
 * tty_read - 从 tty 读取字符到用户缓冲区
 * @channel: tty 号（0 控制台、1/2 串口）
 * @buf: 用户空间缓冲区
 * @nr: 最多读取的字符数
 *
 * 从指定 tty 的规范化队列读取字符到用户缓冲区：处理 VTIME/VMIN 超时与最少
 * 读取数、规范模式下等整行、EOF 处理、信号打断等，读完恢复进程原闹钟值。
 *
 * Return: 返回实际读入的字符数；被信号打断且未读到字符返回 -EINTR，参数非法返回 -1。
 */
int tty_read(unsigned channel, char * buf, int nr)
{
	struct tty_struct * tty;
	char c, * b=buf;
	int minimum,time,flag=0;
	long oldalarm;

	/* 只支持 3 个 tty，且读取字符数不能为负。 */
	if (channel>2 || nr<0) return -1;
	tty = &tty_table[channel];
	/* 保存进程原闹钟值，读完恢复。 */
	oldalarm = current->alarm;
	/* VTIME 以 0.1 秒为单位，这里换算成 jiffies；VMIN 是最少读取字符数。 */
	time = 10L*tty->termios.c_cc[VTIME];
	minimum = tty->termios.c_cc[VMIN];
	/* 若只设置了超时而未设置 VMIN，则取 1：读到至少一个字符或超时即返回。 */
	if (time && !minimum) {
		minimum=1;
		/* 若原闹钟为零或新超时更早，则用本次读取的超时替换之。 */
		if (flag=(!oldalarm || time+jiffies<oldalarm))
			current->alarm = time+jiffies;
	}
	/* 最少读取数不能超过本次请求数。 */
	if (minimum>nr)
		minimum=nr;
	while (nr>0) {
		/* flag 置位说明本函数设置了闹钟；收到 SIGALRM 表示读超时。 */
		if (flag && (current->signal & ALRMMASK)) {
			current->signal &= ~ALRMMASK;
			break;
		}
		/* 收到其他信号则结束读取。 */
		if (current->signal)
			break;
		/* 规范化模式下必须等到一整行可用才读；队列空时也需等待。 */
		if (EMPTY(tty->secondary) || (L_CANON(tty) &&
		!tty->secondary.data && LEFT(tty->secondary)>20)) {
			sleep_if_empty(&tty->secondary);
			continue;
		}
		/* 从 secondary 队列不断取字符送到用户缓冲区。 */
		do {
			GETCH(tty->secondary,c);
			/* 行结束或 EOF 字符要减少队列中的行数计数。 */
			if (c==EOF_CHAR(tty) || c==10)
				tty->secondary.data--;
			/* 规范模式下遇到 EOF 立即返回已读入的字符数。 */
			if (c==EOF_CHAR(tty) && L_CANON(tty))
				return (b-buf);
			else {
				put_fs_byte(c,b++);
				if (!--nr)
					break;
			}
		} while (nr>0 && !EMPTY(tty->secondary));
		/* 非规范模式下若还要继续读，则按 VTIME 重新设置/恢复闹钟。 */
		if (time && !L_CANON(tty))
			if (flag=(!oldalarm || time+jiffies<oldalarm))
				current->alarm = time+jiffies;
			else
				current->alarm = oldalarm;
		/* 规范模式读到字符即可返回；非规范模式需满足 VMIN 才返回。 */
		if (L_CANON(tty)) {
			if (b-buf)
				break;
		} else if (b-buf >= minimum)
			break;
	}
	/* 恢复进程原来的闹钟值。 */
	current->alarm = oldalarm;
	/* 若被信号打断且一个字符也未读到，返回 -EINTR。 */
	if (current->signal && !(b-buf))
		return -EINTR;
	return (b-buf);
}

/**
 * tty_write - 把用户缓冲区数据写入 tty 输出队列
 * @channel: tty 号（0 控制台、1/2 串口）
 * @buf: 用户空间缓冲区
 * @nr: 最多写入的字符数
 *
 * 把用户缓冲区中的数据写入 tty 的输出队列，并按输出模式标志做后处理：
 * CR/NL 转换、ONLCR 时先写 CR、OLCUC 小写转大写；队列满时睡眠等待，
 * 逐批处理并调用具体设备的写函数（con_write 或 rs_write）。
 *
 * Return: 返回实际写入的字符数；参数非法返回 -1。
 */
int tty_write(unsigned channel, char * buf, int nr)
{
	/* 记录已写入 NL、还需补写 CR 的状态。 */
	static cr_flag=0;
	struct tty_struct * tty;
	char c, *b=buf;

	/* 参数检查：只支持 3 个 tty，写入数不能为负。 */
	if (channel>2 || nr<0) return -1;
	tty = channel + tty_table;
	while (nr>0) {
		/* 输出队列满时先睡眠等待腾出空间。 */
		sleep_if_full(&tty->write_q);
		if (current->signal)
			break;
		/* 在队列有空间且还有数据未写时，逐字符处理并放入写队列。 */
		while (nr>0 && !FULL(tty->write_q)) {
			c=get_fs_byte(b);
			/* 根据输出模式标志做输出后处理。 */
			if (O_POST(tty)) {
				if (c=='\r' && O_CRNL(tty))
					c='\n';
				else if (c=='\n' && O_NLRET(tty))
					c='\r';
				/* ONLCR 时先写入 CR，下一轮再写入 LF。 */
				if (c=='\n' && !cr_flag && O_NLCR(tty)) {
					cr_flag = 1;
					PUTCH(13,tty->write_q);
					continue;
				}
				/* OLCUC 时把小写字母转换为大写。 */
				if (O_LCUC(tty))
					c=toupper(c);
			}
			b++; nr--;
			cr_flag = 0;
			PUTCH(c,tty->write_q);
		}
		/* 调用具体设备的写函数：控制台为 con_write，串口为 rs_write。 */
		tty->write(tty);
		/* 还有数据未写完时让出 CPU，等待队列腾空或中断处理推进。 */
		if (nr>0)
			schedule();
	}
	return (b-buf);
}

/*
 * Jeh, sometimes I really like the 386.
 * This routine is called from an interrupt,
 * and there should be absolutely no problem
 * with sleeping even in an interrupt (I hope).
 * Of course, if somebody proves me wrong, I'll
 * hate intel for all time :-). We'll have to
 * be careful and see to reinstating the interrupt
 * chips before calling this, though.
 *
 * I don't think we sleep here under normal circumstances
 * anyway, which is good, as the task sleeping might be
 * totally innocent.
 */
/**
 * do_tty_interrupt - tty 中断的公共 C 入口
 * @tty: tty 号，用作 tty_table 的索引
 *
 * 由中断过程调用，对指定 tty 调用 copy_to_cooked() 完成输入字符的规范化处理。
 */
void do_tty_interrupt(int tty)
{
	copy_to_cooked(tty_table+tty);
}

/**
 * chr_dev_init - 字符设备初始化入口
 *
 * 本版本无需额外操作。
 */
void chr_dev_init(void)
{
}
