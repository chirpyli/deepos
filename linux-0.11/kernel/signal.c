/*
 *  linux/kernel/signal.c
 *
 *  (C) 1991  Linus Torvalds
 */
/*
 * 中文说明：本文件包含内核中所有与信号处理有关的函数：获取/设置信号屏蔽码、
 * signal() 和 sigaction() 系统调用，以及系统调用返回前处理信号的 do_signal()。
 * 信号是 UNIX 中的“软中断”机制，可用来通知进程终端输入、定时器或异常等事件。
 */

#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/segment.h>

#include <signal.h>

volatile void do_exit(int error_code); /* 进程退出函数，定义在 exit.c */

/**
 * sys_sgetmask - sgetmask 系统调用
 *
 * 返回当前进程被阻塞的信号位图。
 *
 * Return: 当前进程的 signal 阻塞掩码。
 */
int sys_sgetmask()
{
	return current->blocked;
}

/**
 * sys_ssetmask - ssetmask 系统调用，设置信号阻塞位图
 * @newmask: 新的信号阻塞位图
 *
 * 设置当前进程的 blocked 位图，并强制清除 SIGKILL 对应位。
 *
 * Return: 设置前的信号阻塞位图。
 */
int sys_ssetmask(int newmask)
{
	int old=current->blocked;

	current->blocked = newmask & ~(1<<(SIGKILL-1));
	return old;
}

/**
 * save_old - 把内核 sigaction 结构复制到用户空间
 * @from: 内核空间源 sigaction 结构地址
 * @to: 用户空间目标地址
 *
 * 先验证用户空间 sizeof(struct sigaction) 字节可写，再逐字节复制。
 */
static inline void save_old(char * from,char * to)
{
	int i;

	verify_area(to, sizeof(struct sigaction));
	for (i=0 ; i< sizeof(struct sigaction) ; i++) {
		put_fs_byte(*from,to);
		from++;
		to++;
	}
}

/**
 * get_new - 从用户空间读取 sigaction 结构
 * @from: 用户空间源地址
 * @to: 内核空间目标 sigaction 结构地址
 *
 * 逐字节读取 sizeof(struct sigaction) 字节到内核空间，调用前由调用者保证来源有效。
 */
static inline void get_new(char * from,char * to)
{
	int i;

	for (i=0 ; i< sizeof(struct sigaction) ; i++)
		*(to++) = get_fs_byte(from++);
}

/**
 * sys_signal - 传统的 signal 系统调用
 * @signum: 信号编号，必须在 1..32 之间且不能是 SIGKILL
 * @handler: 用户注册的信号处理函数地址
 * @restorer: 库提供的处理函数返回后恢复现场的函数地址
 *
 * 按 BSD 语义设置 SA_ONESHOT | SA_NOMASK：处理函数执行一次后恢复默认，
 * 执行期间不阻塞同一信号。signum 非法或试图修改 SIGKILL 时返回 -1。
 *
 * Return: 该信号原来的处理函数指针；非法时返回 -1。
 */
int sys_signal(int signum, long handler, long restorer)
{
	struct sigaction tmp;

	/* 信号号必须在 1..32，且不能修改 SIGKILL。 */
	if (signum<1 || signum>32 || signum==SIGKILL)
		return -1;
	tmp.sa_handler = (void (*)(int)) handler;
	tmp.sa_mask = 0;
	tmp.sa_flags = SA_ONESHOT | SA_NOMASK;
	tmp.sa_restorer = (void (*)(void)) restorer;
	handler = (long) current->sigaction[signum-1].sa_handler;
	current->sigaction[signum-1] = tmp;
	return handler;
}

/**
 * sys_sigaction - 可移植的 sigaction 系统调用
 * @signum: 信号编号，必须在 1..32 之间且不能是 SIGKILL
 * @action: 用户空间的新 sigaction 结构指针
 * @oldaction: 用户空间用于接收旧设置的缓冲区；为空时不写回
 *
 * 改变进程收到指定信号时的行为：先保存旧设置，再写入新设置。若未指定
 * SA_NOMASK，则执行处理函数时自动阻塞该信号本身。
 *
 * Return: 成功返回 0；signum 非法或试图修改 SIGKILL 时返回 -1。
 */
int sys_sigaction(int signum, const struct sigaction * action,
	struct sigaction * oldaction)
{
	struct sigaction tmp;

	if (signum<1 || signum>32 || signum==SIGKILL)
		return -1;
	/* 先保存旧设置，再把用户空间新设置写入当前进程的 sigaction 表。 */
	tmp = current->sigaction[signum-1];
	get_new((char *) action,
		(char *) (signum-1+current->sigaction));
	if (oldaction)
		save_old((char *) &tmp,(char *) oldaction);
	/* 若未指定 SA_NOMASK，则执行处理函数时自动阻塞该信号本身。 */
	if (current->sigaction[signum-1].sa_flags & SA_NOMASK)
		current->sigaction[signum-1].sa_mask = 0;
	else
		current->sigaction[signum-1].sa_mask |= (1<<(signum-1));
	return 0;
}

/**
 * do_signal - 在系统调用或中断返回前处理当前进程的信号
 * @signr: 待处理的信号编号
 * @eax: 进入中断时保存的 eax 寄存器值
 * @ebx: 进入中断时保存的 ebx 寄存器值
 * @ecx: 进入中断时保存的 ecx 寄存器值
 * @edx: 进入中断时保存的 edx 寄存器值
 * @fs: 进入中断时保存的 fs 段寄存器值
 * @es: 进入中断时保存的 es 段寄存器值
 * @ds: 进入中断时保存的 ds 段寄存器值
 * @eip: 进入中断时保存的指令指针，将被改为信号处理函数入口
 * @cs: 进入中断时保存的 cs 段寄存器值
 * @eflags: 进入中断时保存的标志寄存器值
 * @esp: 用户栈指针，将被下移以构造返回帧
 * @ss: 进入中断时保存的 ss 段寄存器值
 *
 * SIG_IGN 直接忽略；SIG_DFL 中 SIGCHLD 忽略，其余按信号终止进程。
 * 若注册了处理函数，则把 eip 改为处理函数入口，在用户栈上构造包含
 * sa_restorer、信号号、可选旧屏蔽码和原寄存器现场的返回帧，并按 sa_mask
 * 阻塞相应信号。
 */
void do_signal(long signr,long eax, long ebx, long ecx, long edx,
	long fs, long es, long ds,
	long eip, long cs, long eflags,
	unsigned long * esp, long ss)
{
	unsigned long sa_handler;
	long old_eip=eip;	/* 保存原来的返回地址 */
	struct sigaction * sa = current->sigaction + signr - 1;
	int longs;
	unsigned long * tmp_esp;

	sa_handler = (unsigned long) sa->sa_handler;
	/* SIG_IGN：忽略该信号，不做任何处理。 */
	if (sa_handler==1)
		return;
	/* SIG_DFL：执行默认动作；SIGCHLD 默认忽略，其余按信号终止进程。 */
	if (!sa_handler) {
		if (signr==SIGCHLD)
			return;
		else
			do_exit(1<<(signr-1));
	}
	/* 传统 signal() 注册的处理函数只执行一次，执行前先恢复为默认。 */
	if (sa->sa_flags & SA_ONESHOT)
		sa->sa_handler = NULL;
	/* 把返回用户态时的指令指针改为信号处理函数入口。 */
	*(&eip) = sa_handler;
	/* 构造返回帧：SA_NOMASK 时 7 个长字，否则还要保存原信号屏蔽码。 */
	longs = (sa->sa_flags & SA_NOMASK)?7:8;
	*(&esp) -= longs;
	verify_area(esp,longs*4);
	tmp_esp=esp;
	/* 依次压入恢复函数、信号号、可选的旧屏蔽码及原寄存器现场。 */
	put_fs_long((long) sa->sa_restorer,tmp_esp++);
	put_fs_long(signr,tmp_esp++);
	if (!(sa->sa_flags & SA_NOMASK))
		put_fs_long(current->blocked,tmp_esp++);
	put_fs_long(eax,tmp_esp++);
	put_fs_long(ecx,tmp_esp++);
	put_fs_long(edx,tmp_esp++);
	put_fs_long(eflags,tmp_esp++);
	put_fs_long(old_eip,tmp_esp++);
	/* 执行处理函数期间阻塞 sa_mask 指定的信号。 */
	current->blocked |= sa->sa_mask;
}
