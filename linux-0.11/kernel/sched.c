/*
 *  linux/kernel/sched.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 'sched.c' is the main kernel file. It contains scheduling primitives
 * (sleep_on, wakeup, schedule etc) as well as a number of simple system
 * call functions (type getpid(), which just extracts a field from
 * current-task
 */
/*
 * sched.c 是内核主文件之一：包含 schedule()、sleep_on()、wake_up()
 * 等调度原语，以及 getpid() 这类只读取 current 字段的简单系统调用。
 */
#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/sys.h>
#include <linux/fdreg.h>
#include <asm/system.h>
#include <asm/io.h>
#include <asm/segment.h>

#include <signal.h>

/* 把信号编号 nr 转换成信号位掩码中的对应位 */
#define _S(nr) (1<<((nr)-1))
/* SIGKILL 和 SIGSTOP 不能被进程阻塞，其余信号属于可阻塞信号 */
#define _BLOCKABLE (~(_S(SIGKILL) | _S(SIGSTOP)))

/**
 * show_task - 显示任务信息并统计未使用的内核栈空间
 * @nr: 任务在 task[] 中的下标
 * @p: 任务的 task_struct 指针
 *
 * 打印 pid 和 state，并从 task_struct 之后开始扫描连续为零的区域，
 * 统计内核栈中尚未使用的字节数。
 */
void show_task(int nr,struct task_struct * p)
{
	int i,j = 4096-sizeof(struct task_struct);

	printk("%d: pid=%d, state=%d, ",nr,p->pid,p->state);
	i=0;
	/* task_struct 位于一页内存的低端，内核栈从页的高端向下增长；
	 * 从 task_struct 之后连续为零的区域就是尚未使用的栈空间。 */
	while (i<j && !((char *)(p+1))[i])
		i++;
	printk("%d (of %d) chars free in kernel stack\n\r",i,j);
}

/**
 * show_stat - 显示所有任务的状态
 *
 * 遍历 task[]，对每个非空任务项调用 show_task() 打印其信息。
 */
void show_stat(void)
{
	int i;

	for (i=0;i<NR_TASKS;i++)
		if (task[i])
			show_task(i,task[i]);
}

/* 8253/8254 计数器 0 的初值：输入时钟 1193180Hz，输出 HZ 次/秒 */
#define LATCH (1193180/HZ)

extern void mem_use(void);

extern int timer_interrupt(void);
extern int system_call(void);

/* 把 task_struct 和内核栈放在同一页中：task_struct 在页首，栈从页尾向下增长 */
union task_union {
	struct task_struct task;
	char stack[PAGE_SIZE];
};

/* task[0] 使用静态分配的 task_union，是系统的 idle 任务 */
static union task_union init_task = {INIT_TASK,};

/* 系统启动以来的时钟滴答数，每个滴答约 10ms */
long volatile jiffies=0;
/* 系统启动时间，以秒为单位 */
long startup_time=0;
/* 指向当前正在运行的任务 */
struct task_struct *current = &(init_task.task);
/* 最近一次使用数学协处理器的任务，用于保存/恢复 x87 状态 */
struct task_struct *last_task_used_math = NULL;

/* 任务表，最多 NR_TASKS 个任务；task[0] 固定是 idle 任务 */
struct task_struct * task[NR_TASKS] = {&(init_task.task), };

/* task 0 的用户态栈 */
long user_stack [ PAGE_SIZE>>2 ] ;

/* head.s 用 lss _stack_start,%esp 建立初始内核栈；b=0x10 是内核数据段选择子 */
struct {
	long * a;
	short b;
	} stack_start = { & user_stack [PAGE_SIZE>>2] , 0x10 };
/*
 *  'math_state_restore()' saves the current math information in the
 * old math state array, and gets the new ones from the current task
 */
/**
 * math_state_restore - 恢复当前任务的协处理器状态
 *
 * 切换任务时，先把上一个使用 x87 的任务的 i387 状态保存到其 task_struct，
 * 再恢复当前任务的 i387 状态。若当前任务尚未使用过协处理器，则执行 fninit
 * 并置位 used_math。若最后一次使用者就是当前任务，则无需恢复。
 */
void math_state_restore()
{
	/* 如果最后一次使用协处理器的就是当前任务，状态无需恢复 */
	if (last_task_used_math == current)
		return;
	__asm__("fwait");
	if (last_task_used_math) {
		__asm__("fnsave %0"::"m" (last_task_used_math->tss.i387));
	}
	last_task_used_math=current;
	if (current->used_math) {
		__asm__("frstor %0"::"m" (current->tss.i387));
	} else {
		__asm__("fninit"::);
		current->used_math=1;
	}
}

/*
 *  'schedule()' is the scheduler function. This is GOOD CODE! There
 * probably won't be any reason to change this, as it should work well
 * in all circumstances (ie gives IO-bound processes good response etc).
 * The one thing you might take a look at is the signal-handler code here.
 *
 *   NOTE!!  Task 0 is the 'idle' task, which gets called when no other
 * tasks can run. It can not be killed, and it cannot sleep. The 'state'
 * information in task[0] is never used.
 */
/**
 * schedule - 选择下一个任务并完成切换
 *
 * 先检查 alarm 定时器并唤醒收到未阻塞信号的可中断睡眠任务，再选择 state 为
 * TASK_RUNNING 且 counter 最大的任务。若所有可运行任务的 counter 都为 0，
 * 则按 counter/2 + priority 重新计算时间片。task[0] 是 idle 任务，不能被杀死或睡眠，
 * 没有其他可运行任务时切换到 task[0]。
 */
void schedule(void)
{
	int i,next,c;
	struct task_struct ** p;

/* check alarm, wake up any interruptible tasks that have got a signal */
/* 检查 alarm 定时器；若有已进入可中断睡眠的任务收到未被阻塞的信号，则唤醒它 */

	for(p = &LAST_TASK ; p > &FIRST_TASK ; --p)
		if (*p) {
			/* alarm 以 jiffies 记录到期时刻，到期后发送 SIGALRM */
			if ((*p)->alarm && (*p)->alarm < jiffies) {
					(*p)->signal |= (1<<(SIGALRM-1));
					(*p)->alarm = 0;
				}
			/* 只考虑未被阻塞的信号；可中断睡眠任务收到信号后转为可运行 */
			if (((*p)->signal & ~(_BLOCKABLE & (*p)->blocked)) &&
			(*p)->state==TASK_INTERRUPTIBLE)
				(*p)->state=TASK_RUNNING;
		}

/* this is the scheduler proper: */
/* 以下是真正的调度选择过程 */

	while (1) {
		c = -1;
		next = 0;
		i = NR_TASKS;
		p = &task[NR_TASKS];
		/* 从后向前扫描任务表，选择 counter 最大的可运行任务；
		 * 从后向前扫描使相同 counter 时优先选择下标较小的任务。 */
		while (--i) {
			if (!*--p)
				continue;
			if ((*p)->state == TASK_RUNNING && (*p)->counter > c)
				c = (*p)->counter, next = i;
		}
		/* c 非 0 表示已经找到可运行任务，跳出循环准备切换 */
		if (c) break;
		/* 所有时间片耗尽：按 counter/2 + priority 重新赋初值 */
		for(p = &LAST_TASK ; p > &FIRST_TASK ; --p)
			if (*p)
				(*p)->counter = ((*p)->counter >> 1) +
						(*p)->priority;
	}
	/* 切换到选中的任务；若没有其它任务，next 默认为 0，即 idle 任务 */
	switch_to(next);
}

/**
 * sys_pause - pause 系统调用，使当前任务进入可中断睡眠
 *
 * 把当前任务置为 TASK_INTERRUPTIBLE 后调用 schedule() 重新调度。
 *
 * Return: 始终返回 0。
 */
int sys_pause(void)
{
	current->state = TASK_INTERRUPTIBLE;
	schedule();
	return 0;
}

/**
 * sleep_on - 使当前任务不可中断地睡眠在等待队列上
 * @p: 等待队列头指针的地址
 *
 * 若 p 为空则直接返回；idle 任务不能睡眠。把当前任务插入队列头并置为
 * TASK_UNINTERRUPTIBLE，调用 schedule() 后唤醒原队首任务。
 */
void sleep_on(struct task_struct **p)
{
	struct task_struct *tmp;

	if (!p)
		return;
	/* idle 任务不能睡眠 */
	if (current == &(init_task.task))
		panic("task[0] trying to sleep");
	/* Linux 0.11 的等待队列由调用者栈上的 tmp 隐式串接：
	 * tmp 保存原队首，当前任务成为新队首。 */
	tmp = *p;
	*p = current;
	current->state = TASK_UNINTERRUPTIBLE;
	schedule();
	/* 被唤醒后，再把原来的队首任务设置为可运行 */
	if (tmp)
		tmp->state=0;
}

/**
 * interruptible_sleep_on - 使当前任务可中断地睡眠在等待队列上
 * @p: 等待队列头指针的地址
 *
 * 把当前任务插入队列头并置为 TASK_INTERRUPTIBLE。若被唤醒时队列头已不是
 * 当前任务，说明又有任务插入到前面，则先唤醒它并重新睡眠；否则清空队列头
 * 并唤醒原先排在前面的任务。
 */
void interruptible_sleep_on(struct task_struct **p)
{
	struct task_struct *tmp;

	if (!p)
		return;
	if (current == &(init_task.task))
		panic("task[0] trying to sleep");
	tmp=*p;
	*p=current;
repeat:	current->state = TASK_INTERRUPTIBLE;
	schedule();
	/* 若醒来时队列头已经不是当前任务，说明又有任务插入到前面，
	 * 先唤醒它，然后自己重新进入可中断睡眠。 */
	if (*p && *p != current) {
		(**p).state=0;
		goto repeat;
	}
	*p=NULL;
	/* 唤醒原先排在前面的任务 */
	if (tmp)
		tmp->state=0;
}

/**
 * wake_up - 唤醒等待队列头上的第一个任务
 * @p: 等待队列头指针的地址
 *
 * 若队列头存在，则将其置为 TASK_RUNNING 并把队列头清空。
 */
void wake_up(struct task_struct **p)
{
	if (p && *p) {
		(**p).state=0;
		*p=NULL;
	}
}

/*
 * OK, here are some floppy things that shouldn't be in the kernel
 * proper. They are here because the floppy needs a timer, and this
 * was the easiest way of doing it.
 */
/*
 * 下面是一些本不应放在内核主体中的软驱处理代码。
 * 因为软驱马达需要定时器，而这样实现最方便，所以放在这里。
 * wait_motor[] 是 4 个软驱的马达等待队列；
 * mon_timer[] 是马达启动所需滴答数；
 * moff_timer[] 是马达自动关闭前的滴答数；
 * current_DOR 缓存数字输出寄存器 FD_DOR 的当前值。
 */
static struct task_struct * wait_motor[4] = {NULL,NULL,NULL,NULL};
static int  mon_timer[4]={0,0,0,0};
static int moff_timer[4]={0,0,0,0};
unsigned char current_DOR = 0x0C;

/**
 * ticks_to_floppy_on - 启动指定软驱马达并返回稳定等待时间
 * @nr: 软驱编号，必须在 0..3 之间
 *
 * 设置 100 秒自动关闭延时，关中断后更新 FD_DOR：必要时选中 nr 号软驱，
 * 若马达位发生变化则设置 HZ/2 个滴答的启动等待时间，且至少等待 2 个滴答。
 *
 * Return: 马达稳定前还需等待的 jiffies 数；nr 大于 3 时 panic。
 */
int ticks_to_floppy_on(unsigned int nr)
{
	extern unsigned char selected;
	unsigned char mask = 0x10 << nr;

	if (nr>3)
		panic("floppy_on: nr>3");
	moff_timer[nr]=10000;		/* 100 s = very big :-) */
	/* 设置为 100 秒，表示暂时不让马达自动关闭 */
	cli();				/* use floppy_off to turn it off */
	/* 关中断，避免修改等待队列和 DOR 时被时钟中断打断 */
	mask |= current_DOR;
	if (!selected) {
		/* 若当前没有选中任何软驱，先选中 nr 号软驱 */
		mask &= 0xFC;
		mask |= nr;
	}
	if (mask != current_DOR) {
		outb(mask,FD_DOR);
		/* DOR 高 4 位表示马达位；若马达位发生变化，需要等待 0.5 秒启动 */
		if ((mask ^ current_DOR) & 0xf0)
			mon_timer[nr] = HZ/2;
		else if (mon_timer[nr] < 2)
			/* 至少等待 2 个滴答，避免返回 0 造成忙等 */
			mon_timer[nr] = 2;
		current_DOR = mask;
	}
	sti();
	return mon_timer[nr];
}

/**
 * floppy_on - 等待指定软驱马达启动完成
 * @nr: 软驱编号
 *
 * 关中断后循环调用 ticks_to_floppy_on()，只要仍需等待就在对应队列上
 * 不可中断地睡眠；完成后开中断。
 */
void floppy_on(unsigned int nr)
{
	cli();
	while (ticks_to_floppy_on(nr))
		sleep_on(nr+wait_motor);
	sti();
}

/**
 * floppy_off - 延迟关闭指定软驱马达
 * @nr: 软驱编号
 *
 * 把对应马达的自动关闭倒计时设置为 3*HZ 个滴答。
 */
void floppy_off(unsigned int nr)
{
	moff_timer[nr]=3*HZ;
}

/**
 * do_floppy_timer - 处理软驱马达定时器
 *
 * 每个时钟滴答由 do_timer() 调用一次。遍历 4 个软驱，依次处理马达启动倒计时、
 * 唤醒等待任务，以及在自动关闭倒计时结束后清除 DOR 中的马达位并写回 FD_DOR。
 */
void do_floppy_timer(void)
{
	int i;
	unsigned char mask = 0x10;

	for (i=0 ; i<4 ; i++,mask <<= 1) {
		/* DOR 高 4 位中对应位为 0，表示该马达未启动，跳过 */
		if (!(mask & current_DOR))
			continue;
		if (mon_timer[i]) {
			/* 启动倒计时结束，唤醒等待该马达的任务 */
			if (!--mon_timer[i])
				wake_up(i+wait_motor);
		} else if (!moff_timer[i]) {
			/* 启动已完成且关闭倒计时结束，关闭马达并写回 DOR */
			current_DOR &= ~mask;
			outb(current_DOR,FD_DOR);
		} else
			/* 尚未到关闭时间，继续递减关闭倒计时 */
			moff_timer[i]--;
	}
}

/* 系统最多同时挂接 64 个定时器 */
#define TIME_REQUESTS 64

/* 定时器链表节点：jiffies 是相对前一项的剩余滴答数，fn 是到期处理函数 */
static struct timer_list {
	long jiffies;
	void (*fn)();
	struct timer_list * next;
} timer_list[TIME_REQUESTS], * next_timer = NULL;

/**
 * add_timer - 注册一个定时器
 * @jiffies: 延后的滴答数；小于等于 0 时立即执行
 * @fn: 到期时调用的处理函数；为空时直接返回
 *
 * 关中断后查找空闲定时器项，按剩余滴答数插入有序链表，并保存相邻项之间的
 * 相对差值。链表为空闲项耗尽时 panic，最后开中断。
 */
void add_timer(long jiffies, void (*fn)(void))
{
	struct timer_list * p;

	if (!fn)
		return;
	cli();
	/* 如果定时值为 0 或负数，立即调用处理函数，且不加入链表 */
	if (jiffies <= 0)
		(fn)();
	else {
		/* 从定时器数组中找一个空闲项 */
		for (p = timer_list ; p < timer_list + TIME_REQUESTS ; p++)
			if (!p->fn)
				break;
		/* 定时器数组已用完则 panic */
		if (p >= timer_list + TIME_REQUESTS)
			panic("No more time requests free");
		p->fn = fn;
		p->jiffies = jiffies;
		p->next = next_timer;
		next_timer = p;
		/* 链表按剩余滴答数从小到大排序，并保存相邻项之间的相对差值；
		 * 这样每次只需递减表头 jiffies 即可判断是否到期。 */
		while (p->next && p->next->jiffies < p->jiffies) {
			p->jiffies -= p->next->jiffies;
			fn = p->fn;
			p->fn = p->next->fn;
			p->next->fn = fn;
			jiffies = p->jiffies;
			p->jiffies = p->next->jiffies;
			p->next->jiffies = jiffies;
			p = p->next;
		}
	}
	sti();
}

/**
 * do_timer - 时钟中断的 C 处理函数
 * @cpl: 中断发生时的当前特权级，0 为内核态，3 为用户态
 *
 * 处理扬声器倒计时，累加当前任务的用户态或内核态时间，递减并触发到期定时器，
 * 再处理软驱马达定时器。当前任务时间片用完且处于用户态时调用 schedule()。
 */
void do_timer(long cpl)
{
	extern int beepcount;
	extern void sysbeepstop(void);

	/* 扬声器发声倒计时结束则关闭扬声器 */
	if (beepcount)
		if (!--beepcount)
			sysbeepstop();

	/* cpl=3 表示用户态，累加用户时间；否则累加内核时间 */
	if (cpl)
		current->utime++;
	else
		current->stime++;

	/* 递减定时器链表表头，处理所有已经到期的定时器 */
	if (next_timer) {
		next_timer->jiffies--;
		while (next_timer && next_timer->jiffies <= 0) {
			void (*fn)(void);
			
			/* 先取出处理函数并清空该项，再摘除该项，最后调用处理函数 */
			fn = next_timer->fn;
			next_timer->fn = NULL;
			next_timer = next_timer->next;
			(fn)();
		}
	}
	/* 若软驱控制器中有马达处于启动状态，处理软驱定时器 */
	if (current_DOR & 0xf0)
		do_floppy_timer();
	/* 当前任务时间片未用完则直接返回 */
	if ((--current->counter)>0) return;
	current->counter=0;
	/* 内核态执行不依赖时间片触发调度 */
	if (!cpl) return;
	schedule();
}

/**
 * sys_alarm - alarm 系统调用，设置报警时间
 * @seconds: 报警时间，单位为秒；小于等于 0 表示取消报警
 *
 * 把当前任务的 alarm 设置为 jiffies + HZ*seconds，并返回原报警的剩余秒数。
 *
 * Return: 原报警剩余秒数，未设置报警时为 0。
 */
int sys_alarm(long seconds)
{
	int old = current->alarm;

	/* current->alarm 以 jiffies 为单位，这里把旧的剩余时间换算回秒 */
	if (old)
		old = (old - jiffies) / HZ;
	/* seconds>0 时设置为 jiffies + HZ*seconds，否则取消报警 */
	current->alarm = (seconds>0)?(jiffies+HZ*seconds):0;
	return (old);
}

/**
 * sys_getpid - getpid 系统调用
 *
 * 返回当前任务的 pid 字段。
 *
 * Return: 当前进程号。
 */
int sys_getpid(void)
{
	return current->pid;
}

/**
 * sys_getppid - getppid 系统调用
 *
 * 返回当前任务的 father 字段。
 *
 * Return: 当前进程的父进程号。
 */
int sys_getppid(void)
{
	return current->father;
}

/**
 * sys_getuid - getuid 系统调用
 *
 * 返回当前任务的真实用户号。
 *
 * Return: 当前进程的 uid 字段。
 */
int sys_getuid(void)
{
	return current->uid;
}

/**
 * sys_geteuid - geteuid 系统调用
 *
 * 返回当前任务的有效用户号。
 *
 * Return: 当前进程的 euid 字段。
 */
int sys_geteuid(void)
{
	return current->euid;
}

/**
 * sys_getgid - getgid 系统调用
 *
 * 返回当前任务的真实组号。
 *
 * Return: 当前进程的 gid 字段。
 */
int sys_getgid(void)
{
	return current->gid;
}

/**
 * sys_getegid - getegid 系统调用
 *
 * 返回当前任务的有效组号。
 *
 * Return: 当前进程的 egid 字段。
 */
int sys_getegid(void)
{
	return current->egid;
}

/**
 * sys_nice - nice 系统调用，调整任务优先级
 * @increment: 优先级调整量；只在调整后 priority 仍大于 0 时生效
 *
 * 从 current->priority 中减去 increment，若结果不大于 0 则忽略本次调整。
 *
 * Return: 始终返回 0。
 */
int sys_nice(long increment)
{
	if (current->priority-increment>0)
		current->priority -= increment;
	return 0;
}

/**
 * sched_init - 初始化调度子系统
 *
 * 检查 sigaction 结构大小，在 GDT 中建立 task[0] 的 TSS/LDT 描述符并清空其余表项，
 * 清除 EFLAGS.NT，加载 TR 和 LDTR 指向 task[0]。随后初始化 8253 定时器通道 0，
 * 设置时钟中断门和系统调用门，并允许 8259A 的 IRQ0。
 */
void sched_init(void)
{
	int i;
	struct desc_struct * p;

	/* sigaction 结构必须正好 16 字节，否则信号返回机制无法工作 */
	if (sizeof(struct sigaction) != 16)
		panic("Struct sigaction MUST be 16 bytes");
	/* 在 GDT 中建立 task 0 的 TSS 描述符和 LDT 描述符 */
	set_tss_desc(gdt+FIRST_TSS_ENTRY,&(init_task.task.tss));
	set_ldt_desc(gdt+FIRST_LDT_ENTRY,&(init_task.task.ldt));
	/* 其余任务的 GDT 表项清零，task[] 置为 NULL */
	p = gdt+2+FIRST_TSS_ENTRY;
	for(i=1;i<NR_TASKS;i++) {
		task[i] = NULL;
		p->a=p->b=0;
		p++;
		p->a=p->b=0;
		p++;
	}
/* Clear NT, so that we won't have troubles with that later on */
	/* 清除 EFLAGS.NT，避免后续 iret 被当作任务返回 */
	__asm__("pushfl ; andl $0xffffbfff,(%esp) ; popfl");
	/* 加载任务寄存器和局部描述符表寄存器，均指向 task 0 */
	ltr(0);
	lldt(0);
	/* 8253 通道 0：二进制计数、方式 3、先低字节后高字节 */
	outb_p(0x36,0x43);		/* binary, mode 3, LSB/MSB, ch 0 */
	outb_p(LATCH & 0xff , 0x40);	/* LSB */
	outb(LATCH >> 8 , 0x40);	/* MSB */
	/* 设置时钟中断门 0x20，并允许 8259A 的 IRQ0 */
	set_intr_gate(0x20,&timer_interrupt);
	outb(inb_p(0x21)&~0x01,0x21);
	/* 设置系统调用门 0x80，用户态通过 int 0x80 进入内核 */
	set_system_gate(0x80,&system_call);
}
