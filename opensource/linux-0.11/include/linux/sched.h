/*
 * 进程（任务）管理的核心数据结构与宏：
 * task_struct（进程控制块）、TSS/LDT 布局、任务状态、调度接口，
 * 以及 GDT 中 TSS/LDT 描述符项和段描述符读写宏。
 */
#ifndef _SCHED_H
#define _SCHED_H

#define NR_TASKS 64		/* 系统最大任务（进程）数，也是 task[] 数组长度 */
#define HZ 100			/* 时钟中断频率：100Hz，即每个 tick 为 10ms */

#define FIRST_TASK task[0]		/* 任务数组首项（任务 0，idle） */
#define LAST_TASK task[NR_TASKS-1]	/* 任务数组末项，供逆序扫描 */

#include <linux/head.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <signal.h>

#if (NR_OPEN > 32)
#error "Currently the close-on-exec-flags are in one word, max 32 files/proc"
#endif

/*
 * 任务状态（task_struct.state）：调度器只从 TASK_RUNNING 的任务里选下一个运行者。
 */
#define TASK_RUNNING		0	/* 可运行：就绪或正在运行 */
#define TASK_INTERRUPTIBLE	1	/* 可中断睡眠：收到信号即可唤醒 */
#define TASK_UNINTERRUPTIBLE	2	/* 不可中断睡眠：只能由 wake_up 唤醒 */
#define TASK_ZOMBIE		3	/* 僵尸：已退出，等待父进程 wait 回收 */
#define TASK_STOPPED		4	/* 已停止：收到 SIGSTOP 等信号后暂停 */

#ifndef NULL
#define NULL ((void *) 0)
#endif

/* 进程地址空间（页表）操作，实现在 mm/memory.c */
extern int copy_page_tables(unsigned long from, unsigned long to, long size);
extern int free_page_tables(unsigned long from, unsigned long size);

/* 调度器与内核公共接口 */
extern void sched_init(void);		/* 建立任务 0 的 TSS/LDT，初始化定时器和中断门 */
extern void schedule(void);		/* 选择下一个可运行任务并切换 */
extern void trap_init(void);		/* 安装异常/中断门 */
extern void panic(const char * str);	/* 不可恢复错误：打印信息后停机 */
extern int tty_write(unsigned minor,char * buf,int count);	/* 控制台输出 */

typedef int (*fn_ptr)();		/* 系统调用处理函数指针 */

/*
 * i387 协处理器（FPU）的硬件状态，任务切换时按需保存/恢复。
 * st_space 保存 8 个 80 位浮点寄存器，共 80 字节。
 */
struct i387_struct {
	long	cwd;		/* 控制字（control word） */
	long	swd;		/* 状态字（status word） */
	long	twd;		/* 标记字（tag word） */
	long	fip;		/* 指令指针（instruction pointer） */
	long	fcs;		/* 指令指针选择子（code selector） */
	long	foo;		/* 操作数指针（operand pointer） */
	long	fos;		/* 操作数指针选择子（operand selector） */
	long	st_space[20];	/* 8*10 bytes for each FP-reg = 80 bytes，8 个 80 位浮点寄存器 */
};

/*
 * 32 位硬件 TSS（Task State Segment）。
 * Linux 0.11 用 ljmp 到 TSS 选择子触发硬件任务切换：CPU 会从旧 TSS
 * 保存全部寄存器，再从新 TSS 恢复，因此这里保存了一个任务的完整 CPU 现场。
 * 注意：结构布局由 x86 硬件规定，不能调整字段顺序。
 */
struct tss_struct {
	long	back_link;	/* 16 high bits zero；链接到前一个 TSS（0 表示无） */
	long	esp0;		/* ring0 栈指针：从用户态进内核时使用 */
	long	ss0;		/* 16 high bits zero；ring0 栈段选择子 */
	long	esp1;
	long	ss1;		/* 16 high bits zero */
	long	esp2;
	long	ss2;		/* 16 high bits zero */
	long	cr3;		/* 页目录物理基址 */
	long	eip;		/* 恢复执行时的指令指针 */
	long	eflags;
	long	eax,ecx,edx,ebx;	/* 通用寄存器 */
	long	esp;
	long	ebp;
	long	esi;
	long	edi;
	long	es;		/* 16 high bits zero */
	long	cs;		/* 16 high bits zero */
	long	ss;		/* 16 high bits zero */
	long	ds;		/* 16 high bits zero */
	long	fs;		/* 16 high bits zero */
	long	gs;		/* 16 high bits zero */
	long	ldt;		/* 16 high bits zero；该任务的 LDT 选择子 */
	long	trace_bitmap;	/* bits: trace 0, bitmap 16-31；调试陷阱位图 */
	struct i387_struct i387;	/* 协处理器状态 */
};

/*
 * 进程控制块（PCB）。0.11 中一个 task 就是一个进程，没有线程概念。
 * 前 6 个字段被底层代码按固定偏移直接访问（如 system_call.s），顺序不可改动。
 */
struct task_struct {
/* these are hardcoded - don't touch（以下字段被底层代码按固定偏移依赖，顺序不可改） */
	long state;	/* -1 unrunnable, 0 runnable, >0 stopped；状态值见 TASK_* 宏 */
	long counter;		/* 本次时间片剩余 tick 数，减到 0 触发调度 */
	long priority;		/* 基础优先级，counter 耗尽后按它重新分配时间片 */
	long signal;		/* 待处理信号位图，第 n 位对应信号 n+1 */
	struct sigaction sigaction[32];	/* 各信号的处理函数、掩码和标志 */
	long blocked;	/* bitmap of masked signals；被阻塞（屏蔽）的信号位图 */
/* various fields（进程标识、地址空间、凭证与统计信息） */
	int exit_code;		/* 退出码，供父进程 wait 读取 */
	unsigned long start_code,end_code,end_data,brk,start_stack;	/* 代码/数据/堆/栈边界 */
	long pid,father,pgrp,session,leader;	/* 进程号、父进程号、进程组、会话、会话首进程标志 */
	unsigned short uid,euid,suid;	/* 用户 ID：真实、有效、保存的 setuid */
	unsigned short gid,egid,sgid;	/* 组 ID：真实、有效、保存的 setgid */
	long alarm;		/* 定时器到期时刻（jiffies），0 表示未设置 */
	long utime,stime,cutime,cstime,start_time;	/* 用户/内核态时间、子进程时间、启动时刻 */
	unsigned short used_math;	/* 是否使用过协处理器，决定切换时是否保存 FPU 状态 */
/* file system info（文件系统上下文） */
	int tty;		/* -1 if no tty, so it must be signed；控制终端号，-1 表示无 */
	unsigned short umask;	/* 创建文件时的权限掩码 */
	struct m_inode * pwd;	/* 当前工作目录 inode */
	struct m_inode * root;	/* 根目录 inode */
	struct m_inode * executable;	/* 当前可执行文件 inode，用于缺页时按需装载 */
	unsigned long close_on_exec;	/* exec 时自动关闭的文件描述符位图 */
	struct file * filp[NR_OPEN];	/* 打开文件表，下标即文件描述符 */
/* ldt for this task 0 - zero 1 - cs 2 - ds&ss（本任务的 LDT：0 空、1 代码段、2 数据/栈段） */
	struct desc_struct ldt[3];
/* tss for this task（本任务的硬件 TSS，供硬件任务切换使用） */
	struct tss_struct tss;
};

/*
 *  INIT_TASK is used to set up the first task table, touch at
 * your own risk!. Base=0, limit=0x9ffff (=640kB)
 *
 * INIT_TASK：静态初始化任务 0（init_task），字段顺序必须与 task_struct 完全一致。
 * 用户态代码段/数据段的 base=0、limit=0x9ffff（640KB），
 * 因为 0 号进程在 exec 之前直接复用内核映像所在的低端内存。
 * TSS 的 esp0 指向 init_task 所在页的页顶，作为 0 号进程的内核栈；
 * ldt=_LDT(0) 选取 GDT 中 0 号任务的 LDT 描述符。
 */
#define INIT_TASK \
/* state etc：state=TASK_RUNNING，counter=15，priority=15 */	{ 0,15,15, \
/* signals：signal=0，sigaction[32] 全空，blocked=0 */	0,{{},},0, \
/* ec,brk...：exit_code 及 start_code/end_code/end_data/brk/start_stack 均为 0 */	0,0,0,0,0,0, \
/* pid etc..：pid=0，father=-1，pgrp/session/leader=0 */	0,-1,0,0,0, \
/* uid etc：uid/euid/suid/gid/egid/sgid 均为 0（root） */	0,0,0,0,0,0, \
/* alarm：alarm 与 utime/stime/cutime/cstime/start_time 均为 0 */	0,0,0,0,0,0, \
/* math：used_math=0，尚未使用协处理器 */	0, \
/* fs info：tty=-1，umask=0022，pwd/root/executable=NULL，close_on_exec=0 */	-1,0022,NULL,NULL,NULL,0, \
/* filp：打开文件表全空 */	{NULL,}, \
	{ \
		{0,0}, \
/* ldt：0 号空描述符；代码段与数据段 DPL=3、limit=0x9f 页（640KB） */	{0x9f,0xc0fa00}, \
		{0x9f,0xc0f200}, \
	}, \
/*tss：back_link=0，esp0=init_task 页顶，ss0=0x10，cr3=&pg_dir，其余现场初值 */	{0,PAGE_SIZE+(long)&init_task,0x10,0,0,0,0,(long)&pg_dir,\
	 0,0,0,0,0,0,0,0, \
	 0,0,0x17,0x17,0x17,0x17,0x17,0x17, \
	 _LDT(0),0x80000000, \
		{} \
	}, \
}

extern struct task_struct *task[NR_TASKS];	/* 全局任务表，下标即任务号；空槽为 NULL */
extern struct task_struct *last_task_used_math;	/* 最后使用过 FPU 的任务，用于惰性保存状态 */
extern struct task_struct *current;		/* 当前运行任务的 PCB 指针 */
extern long volatile jiffies;			/* 自开机以来的时钟 tick 数 */
extern long startup_time;			/* 开机时的 Unix 时间戳（秒） */

#define CURRENT_TIME (startup_time+jiffies/HZ)	/* 当前墙上时间：开机时间 + 已运行的秒数 */

extern void add_timer(long jiffies, void (*fn)(void));	/* 注册定时器：到期后调用 fn */
extern void sleep_on(struct task_struct ** p);		/* 不可中断睡眠，等待队列头 *p */
extern void interruptible_sleep_on(struct task_struct ** p);	/* 可被信号唤醒的睡眠 */
extern void wake_up(struct task_struct ** p);		/* 唤醒等待队列 *p 上的任务 */

/*
 * Entry into gdt where to find first TSS. 0-nul, 1-cs, 2-ds, 3-syscall
 * 4-TSS0, 5-LDT0, 6-TSS1 etc ...
 *
 * GDT 布局：0 空、1 内核代码、2 内核数据、3 系统调用相关，
 * 从第 4 项起每个任务占两项：TSS(n) 在 4+2n，LDT(n) 在 5+2n。
 */
#define FIRST_TSS_ENTRY 4		/* 0 号任务 TSS 描述符在 GDT 中的下标 */
#define FIRST_LDT_ENTRY (FIRST_TSS_ENTRY+1)	/* 0 号任务 LDT 描述符的下标 */
#define _TSS(n) ((((unsigned long) n)<<4)+(FIRST_TSS_ENTRY<<3))	/* 任务 n 的 TSS 选择子：n*16+0x20 */
#define _LDT(n) ((((unsigned long) n)<<4)+(FIRST_LDT_ENTRY<<3))	/* 任务 n 的 LDT 选择子：n*16+0x28 */
#define ltr(n) __asm__("ltr %%ax"::"a" (_TSS(n)))	/* 加载任务寄存器 TR，指向任务 n 的 TSS */
#define lldt(n) __asm__("lldt %%ax"::"a" (_LDT(n)))	/* 加载局部描述符表寄存器 LDTR */
/* 读取当前 TR 选择子并换算成任务号：减去 TSS0 选择子后右移 4 位 */
#define str(n) \
__asm__("str %%ax\n\t" \
	"subl %2,%%eax\n\t" \
	"shrl $4,%%eax" \
	:"=a" (n) \
	:"a" (0),"i" (FIRST_TSS_ENTRY<<3))
/*
 *	switch_to(n) should switch tasks to task nr n, first
 * checking that n isn't the current task, in which case it does nothing.
 * This also clears the TS-flag if the task we switched to has used
 * tha math co-processor latest.
 *
 * 切换到任务 n：先比较 n 与 current，相同则什么都不做。
 * __tmp 是一个远指针（偏移 + 选择子），把选择子设为任务 n 的 TSS 后执行 ljmp，
 * 由 CPU 硬件完成任务切换：当前寄存器写入旧 TSS，再从新 TSS 恢复现场。
 * 若目标任务最近用过协处理器，则执行 clts 清除 CR0.TS，避免 FPU 指令触发异常。
 */
#define switch_to(n) {\
struct {long a,b;} __tmp; \
__asm__("cmpl %%ecx,_current\n\t" \
	"je 1f\n\t" \
	"movw %%dx,%1\n\t" \
	"xchgl %%ecx,_current\n\t" \
	"ljmp %0\n\t" \
	"cmpl %%ecx,_last_task_used_math\n\t" \
	"jne 1f\n\t" \
	"clts\n" \
	"1:" \
	::"m" (*&__tmp.a),"m" (*&__tmp.b), \
	"d" (_TSS(n)),"c" ((long) task[n])); \
}

/* 把地址 n 向上对齐到 4KB 页边界 */
#define PAGE_ALIGN(n) (((n)+0xfff)&0xfffff000)

/*
 * 段描述符字段读写：x86 描述符的 base/limit 被拆成不连续的多段存放，
 * 下面这些宏按描述符的内存布局拼装或提取字段。
 */

/* 把 32 位基址 base 写入描述符 addr 的 base 字段（偏移 2/4/7 字节） */
#define _set_base(addr,base) \
__asm__("movw %%dx,%0\n\t" \
	"rorl $16,%%edx\n\t" \
	"movb %%dl,%1\n\t" \
	"movb %%dh,%2" \
	::"m" (*((addr)+2)), \
	  "m" (*((addr)+4)), \
	  "m" (*((addr)+7)), \
	  "d" (base) \
	:"dx")

/* 把 limit 写入描述符的 limit 字段（偏移 0/6 字节），保留粒度位 */
#define _set_limit(addr,limit) \
__asm__("movw %%dx,%0\n\t" \
	"rorl $16,%%edx\n\t" \
	"movb %1,%%dh\n\t" \
	"andb $0xf0,%%dh\n\t" \
	"orb %%dh,%%dl\n\t" \
	"movb %%dl,%1" \
	::"m" (*(addr)), \
	  "m" (*((addr)+6)), \
	  "d" (limit) \
	:"dx")

/* 设置 LDT 描述符的基址；limit 以字节为单位传入，内部换算成 4KB 页数 */
#define set_base(ldt,base) _set_base( ((char *)&(ldt)) , base )
#define set_limit(ldt,limit) _set_limit( ((char *)&(ldt)) , (limit-1)>>12 )

/* 从描述符 addr 的 base 字段（偏移 2/4/7 字节）拼出 32 位基址 */
#define _get_base(addr) ({\
unsigned long __base; \
__asm__("movb %3,%%dh\n\t" \
	"movb %2,%%dl\n\t" \
	"shll $16,%%edx\n\t" \
	"movw %1,%%dx" \
	:"=d" (__base) \
	:"m" (*((addr)+2)), \
	 "m" (*((addr)+4)), \
	 "m" (*((addr)+7))); \
__base;})

/* 读取 LDT 描述符 ldt 的基址 */
#define get_base(ldt) _get_base( ((char *)&(ldt)) )

/* 读取选择子 segment 对应段的限长，+1 后即为段的字节大小（LSL 会展开粒度位） */
#define get_limit(segment) ({ \
unsigned long __limit; \
__asm__("lsll %1,%0\n\tincl %0":"=r" (__limit):"r" (segment)); \
__limit;})

#endif
