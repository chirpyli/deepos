---
title: "Linux 0.11 内核初始化与进程调度"
slug: linux-init
description: "从 main() 的内核初始化到 0 号进程、fork 与 schedule()，讲清楚 Linux 0.11 如何从单执行流进入多进程调度。"
category: linux0.11
order: 30
tags: [linux-0.11, kernel-init, process-scheduling]
draft: false
---

# Linux 0.11 内核初始化与进程调度

`head.s`执行完进入`main()`时，CPU已处于保护模式并开启了分页，GDT/IDT 也已建立。但中断仍处于关闭状态，系统只有一个执行流、还没有任务调度、设备驱动和文件系统，因此无法运行用户程序。即，当前内核还在初始化阶段，还没有完成内核的初始化，没有进程调度，不能执行用户应用程序，需要内核进行一段初始化工作，完成之后才能执行用户应用程序。

## 内核初始化

经过`head.s`后，此时CPU只会顺序执行内核代码，此时没有应用程序，没有其他进程，只有内核代码，需要内核逐步完成初始化工作，让内核进入有内存管理，有中断，有进程调度，能运行用户应用程序的完整操作系统环境。

经过内核初始化后，需要交付给用户一个可被中断，可运行用户应用程序，可进行进程调度的系统，并且需要由内核态切换到用户态。否则用户怎么使用呢。


![image](../assets/linux0.11/Linux-0.11-内核初始化流程.png)

Linux内核初始化代码如下：
```c++
/*
 * 内核初始化主程序。head.s 通过 ret 进入这里；
 * 初始化结束后以任务 0（idle/空闲任务）的身份运行。
 */
void main(void)		/* This really IS void, no error here. */
{			/* The startup routine assumes (well, ...) this */
/*
 * Interrupts are still disabled. Do necessary setups, then
 * enable them
 *
 * 此时中断仍被禁止；完成必要的初始化后再执行 sti() 开中断。
 */
	ROOT_DEV = ORIG_ROOT_DEV;	/* 取 setup.s 保存的根设备号 */
	drive_info = DRIVE_INFO;	/* 复制启动时保存的硬盘参数表 */
	memory_end = (1<<20) + (EXT_MEM_K<<10);	/* 1MB + 扩展内存（KB 转字节） */
	memory_end &= 0xfffff000;		/* 按 4KB 页边界向下对齐 */
	if (memory_end > 16*1024*1024)		/* Linux 0.11 只管理前 16MB */
		memory_end = 16*1024*1024;
	if (memory_end > 12*1024*1024)		/* 大于 12MB：缓冲区末端设为 4MB */
		buffer_memory_end = 4*1024*1024;
	else if (memory_end > 6*1024*1024)	/* 大于 6MB：缓冲区末端设为 2MB */
		buffer_memory_end = 2*1024*1024;
	else					/* 否则缓冲区末端设为 1MB */
		buffer_memory_end = 1*1024*1024;
	main_memory_start = buffer_memory_end;	/* 主内存从缓冲区末端之后开始 */
#ifdef RAMDISK
	main_memory_start += rd_init(main_memory_start, RAMDISK*1024);	/* 若启用 RAMDISK，先划出内存盘 */
#endif
	mem_init(main_memory_start,memory_end);	/* 内存管理初始化 */
	trap_init();				/* 陷阱门/异常入口初始化 */
	blk_dev_init();				/* 块设备初始化 */
	chr_dev_init();				/* 字符设备初始化 */
	tty_init();				/* tty/终端初始化 */
	time_init();				/* 从 CMOS 读取开机时间 */
	sched_init();				/* 进程调度初始化，建立任务 0 的 TSS/LDT */
	buffer_init(buffer_memory_end);		/* 缓冲区管理初始化 */
	hd_init();				/* 硬盘初始化 */
	floppy_init();				/* 软盘初始化 */
	sti();					/* 所有初始化完成，开中断 */

	// 内核态（特权级0）切换到用户态（特权级3），main()变成进程0，内核把自己降级为进程0，fork出第一个进程init
	// 从此系统进入多进程调度时代
	move_to_user_mode();			/* 通过 iret 构造用户态返回现场，切到用户态 */
	if (!fork()) {				/* 子进程（任务1/init）返回 0，进入 init() */
		init();  // init进程，装根文件系统，起shell
	}
/*
 *   NOTE!!   For any other task 'pause()' would mean we have to get a
 * signal to awaken, but task0 is the sole exception (see 'schedule()')
 * as task 0 gets activated at every idle moment (when no other tasks
 * can run). For task0 'pause()' just means we go check if some other
 * task can run, and if not we return here.
 *
 * 任务0没有其他任务可运行时会被调度器反复激活，因此对任务0来说
 * pause() 只是“去检查有没有其他任务可运行”，没有任务时再回到这里。
 */
	for(;;) pause();
}
```

Inter 80x86CPU共有4个保护级，0级最高优先级，3级最低。Linux 0.11操作系统使用了CPU的0和3两个保护级。


## 进程

进程是操作系统提供的最核心的抽象。Linux 0.11是单CPU多任务操作系统。进程是多任务需求的产物。为了让单CPU可以并发执行多个程序，操作系统需要把正在运行的程序暂停，即将一个程序执行一半时进行挂起，然后执行另一个程序，之后再挂起，恢复之前挂起的程序继续运行。这就需要在程序挂起前，需要将执行现场（PC、寄存器、栈等）保存下来，这份可保存可恢复的执行状态是进程可调度的核心。进程就是这么被抽象出来，进一步有了进程的生命周期（就绪、运行、阻塞等），进程优先级，进程调度，进程通信，进程同步，进程资源隔离等。

我们需要进程，简化编程模型，使得每个程序都认为自己独占CPU和内存资源，进行资源隔离与保护，使得用户开发程序时不用关心A程序会与B程序对某段资源占用与访问的冲突。我们需要进程进行并发执行，使得CPU可以并发执行多个程序，而不是一个程序长时间独占CPU执行，其他程序长时间无法执行。

进程抽象的核心是如何保存进行执行环境（上下文），如何恢复，如何进行资源隔离与保护，如何调度。

**资源隔离与保护**，每个进程拥有独立的地址空间。`fork`时给新进程分配独立的线性地址基址。
```c++
/*
 * 为新进程复制内存管理信息：设置代码段和数据段的基址/长度，
 * 复制父进程页表。本版本要求代码段和数据段重合。
 * nr 是新任务在任务数组中的索引，p 指向其 task_struct。
 */
int copy_mem(int nr,struct task_struct * p)
{
	unsigned long old_data_base,new_data_base,data_limit;
	unsigned long old_code_base,new_code_base,code_limit;

	/* 读取当前进程代码段/数据段描述符的限长与基址。 */
	code_limit=get_limit(0x0f);
	data_limit=get_limit(0x17);
	old_code_base = get_base(current->ldt[1]);
	old_data_base = get_base(current->ldt[2]);
	/* Linux 0.11 不支持代码和数据分开的进程空间。 */
	if (old_data_base != old_code_base)
		panic("We don't support separate I&D");
	if (data_limit < code_limit)
		panic("Bad data_limit");
	/* 新进程在线性地址空间中占据 nr*64MB 的位置，并设置其 LDT。 */
	new_data_base = new_code_base = nr * 0x4000000;    // 给新进程分配独立的线性地址基址
	p->start_code = new_code_base;
	set_base(p->ldt[1],new_code_base);
	set_base(p->ldt[2],new_data_base);
	/* 复制页表；失败时释放刚建立的页表并返回错误。 */
	if (copy_page_tables(old_data_base,new_data_base,data_limit)) {
		free_page_tables(new_data_base,data_limit);
		return -ENOMEM;
	}
	return 0;
}
```

这里面临一个十分重要的问题，第一个进程如何创建？


### 0号进程

Linux 0.11是单CPU上的多任务操作系统，内核用`task[NR_TASKS]`保存任务，`NR_TASKS = 64`，其中包含固定的`task[0] idle`任务。每个`task_struct`中有`counter`表示剩余时间片。周期性时钟中断会递减当前任务的`counter`；当时间片耗尽，或任务阻塞、退出、系统调用返回需要重新调度时，`schedule()`会扫描任务数组，选择`counter`最大的`TASK_RUNNING`任务，然后通过`switch_to()`切换上下文，让另一个任务继续执行。

```
单 CPU
  + task[64] 中的多个 task_struct
  + 周期性时钟中断递减 counter
  + 阻塞/退出/系统调用返回触发调度
  + schedule() 选择 counter 最大的就绪任务
  + switch_to() 切换 TSS 上下文
= 多任务

```
我们知道进程是通过`fork`系统调用从父进程`fork`创建的，但是第一个进程是怎么创建的呢？第一个进程是由内核在初始化阶段构建的，被称为0号进程。0号进程肯定是无法通过`fork`系统调用去创建的。在编译期静态构建0号进程的`task_struct`。

```c

/* task[0] 使用静态分配的 task_union，是系统的 idle 任务 */
static union task_union init_task = {INIT_TASK,};  // 静态初始化任务 0（init_task）

/* 指向当前正在运行的任务 */
struct task_struct *current = &(init_task.task);

/* 任务表，最多 NR_TASKS = 64 个任务；task[0] 固定是 idle 任务 */
struct task_struct * task[NR_TASKS] = {&(init_task.task), };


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

/* 调度初始化：建立task 0的TSS/LDT，初始化8253定时器并设置中断门 */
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

```



### 进程创建

我们知道进程创建是通过`fork`系统调用实现的，我们具体看以下其创建过程。
- 先为fork找到一个空闲的任务数组项，并找到一个可用的PID
- 调用copy_process创建子进程


```c++
// sys_fork 的低级入口：先调用 find_empty_process() 取得 pid，
// 若成功则把寄存器和 pid 压栈，调用 copy_process() 创建子进程。
_sys_fork:
	call _find_empty_process  // 分配进程槽位和PID，结果放入eax
	testl %eax,%eax
	js 1f
	push %gs          // 开始压栈，copy_process的参数
	pushl %esi
	pushl %edi
	pushl %ebp
	pushl %eax
	call _copy_process  // 创建子进程的核心实现
	addl $20,%esp
1:	ret
```
任务数组`task[NR_TASKS]`：
```c++
long last_pid=0;	/* 最近分配的进程号，由 find_empty_process() 更新 */

/* 任务表，最多 NR_TASKS 个任务；task[0] 固定是 idle 任务 */
struct task_struct * task[NR_TASKS] = {&(init_task.task), };

/* 指向当前正在运行的任务 */
struct task_struct *current = &(init_task.task);

/*
 * 为 fork 找一个空闲的任务数组项，并产生一个未被使用的进程号。
 * 返回任务数组下标；若没有空项则返回 -EAGAIN。
 */
int find_empty_process(void)
{
	int i;

	repeat:
		/* 先递增 last_pid，溢出时从 1 重新开始。 */
		if ((++last_pid)<0) last_pid=1;
		/* 若该 pid 已被占用，重新取下一个。 */
		for(i=0 ; i<NR_TASKS ; i++)
			if (task[i] && task[i]->pid == last_pid) goto repeat;
	/* 从 1 开始查找空任务表项；0 号任务保留给系统。 */
	for(i=1 ; i<NR_TASKS ; i++)
		if (!task[i])
			return i;
	return -EAGAIN;
}
```

进程核心创建过程:
- 构造`task_struct`，复制父进程信息，设置子进程的TSS，最后复制内存页表
- 放入任务数组中`task[nr] = p;`
- 处理父子进程的共享资源，文件等
- 在GDT中登记新任务的TSS和LDT描述符。
- 设置`p->state = TASK_RUNNING;`，表示子进程可进行调度了


```c++
/*
 * fork 的主处理函数：为新进程申请一页存放 task_struct，复制父进程信息，
 * 根据中断/系统调用压栈的寄存器值设置子进程的 TSS，最后复制内存页表。
 * nr 是 find_empty_process() 找到的任务数组索引。
 */
int copy_process(int nr,long ebp,long edi,long esi,long gs,long none,
		long ebx,long ecx,long edx,
		long fs,long es,long ds,
		long eip,long cs,long eflags,long esp,long ss)
{
	struct task_struct *p;
	int i;
	struct file *f;

	/* 申请一页内存作为新进程的 task_struct，失败则稍后重试。 */
	p = (struct task_struct *) get_free_page();
	if (!p)
		return -EAGAIN;
	task[nr] = p;
	*p = *current;	/* NOTE! this doesn't copy the supervisor stack */
	/* 先把子进程置为不可中断状态，初始化只在完成所有设置后才变为可运行。 */
	p->state = TASK_UNINTERRUPTIBLE;
	p->pid = last_pid;  // 设置进程PID
	p->father = current->pid;  // 父进程PID
	p->counter = p->priority;  
	p->signal = 0;	/* 清空信号位图 */
	p->alarm = 0;	/* 清空定时闹钟 */
	p->leader = 0;		/* process leadership doesn't inherit */
	/* 重置进程执行时间统计，并记录创建时刻。 */
	p->utime = p->stime = 0;
	p->cutime = p->cstime = 0;
	p->start_time = jiffies;
	/* 填写 TSS：内核态堆栈指向新任务页顶端，段选择子只保留低 16 位。 */
	p->tss.back_link = 0;
	p->tss.esp0 = PAGE_SIZE + (long) p;	/* 内核态堆栈指针 */
	p->tss.ss0 = 0x10;	/* 内核数据段选择子 */
	p->tss.eip = eip;
	p->tss.eflags = eflags;
	p->tss.eax = 0;	/* fork 在子进程中返回 0 */
	p->tss.ecx = ecx;
	p->tss.edx = edx;
	p->tss.ebx = ebx;
	p->tss.esp = esp;
	p->tss.ebp = ebp;
	p->tss.esi = esi;
	p->tss.edi = edi;
	p->tss.es = es & 0xffff;
	p->tss.cs = cs & 0xffff;
	p->tss.ss = ss & 0xffff;
	p->tss.ds = ds & 0xffff;
	p->tss.fs = fs & 0xffff;
	p->tss.gs = gs & 0xffff;
	p->tss.ldt = _LDT(nr);	/* 该任务 LDT 在 GDT 中的选择子 */
	p->tss.trace_bitmap = 0x80000000;	/* 高 16 位有效，此处不启用调试陷阱 */
	/* 若父进程使用过协处理器，清除 TS 并保存其状态到子进程 TSS。 */
	if (last_task_used_math == current)
		__asm__("clts ; fnsave %0"::"m" (p->tss.i387));
	/* 复制内存页表；失败则撤销任务表项并释放申请的页。 */
	// 仅复制页表，每个进程都有自己的页表，子进程刚创建是页表内容继承自父进程，父子页表项指向同一物理页，
	// 但需要清除子进程中继承父进程的页表项中的R/W，设置为只读，当子进程对只读页进行写时，触发页异常，申请新页，复制页面内容到新页，将页表项置为可写
	if (copy_mem(nr,p)) { 
		task[nr] = NULL;
		free_page((long) p);
		return -EAGAIN;
	}
	/* 子进程共享父进程打开的文件和目录，因此增加相应引用计数。 */
	for (i=0; i<NR_OPEN;i++)
		if (f=p->filp[i])
			f->f_count++;
	if (current->pwd)
		current->pwd->i_count++;
	if (current->root)
		current->root->i_count++;
	if (current->executable)
		current->executable->i_count++;
	/* 在 GDT 中登记新任务的 TSS 和 LDT 描述符。 */
	set_tss_desc(gdt+(nr<<1)+FIRST_TSS_ENTRY,&(p->tss));
	set_ldt_desc(gdt+(nr<<1)+FIRST_LDT_ENTRY,&(p->ldt));
	p->state = TASK_RUNNING;	/* do this last, just in case */
	return last_pid;	/* 父进程得到子进程号；子进程中 eax 被置为 0 */
}
```

### 进程调度
单CPU上同时存在多份被保存好的执行现场，调度器选择其中一份装载到CPU上继续运行。触发进程调度的情况比较多，例如进程执行完毕退出，时间片到期轮转等。这里我们重点分析时间片轮转的情况。硬件定时器产生周期性中断，中断把CPU从当前进程拉进内核；内核在中断处理中递减当前进程时间片；时间片耗尽后调用`schedule()`选择下一个进程；`switch_to()`借助TSS让CPU硬件完成上下文切换。
```c++
硬件定时器 8253/8254
    ↓
8259A IRQ0
    ↓
CPU 中断响应 int 0x20
    ↓
_timer_interrupt
    ↓
do_timer() 递减 current->counter
    ↓
counter 耗尽且处于用户态
    ↓
schedule()
    ↓
扫描 task[]，选择 counter 最大的 TASK_RUNNING 任务
    ↓
switch_to(next)
    ↓
ljmp 到目标 TSS
    ↓
CPU 硬件保存旧现场、加载新现场
    ↓
next 进程运行

```

在Linux内核初始化阶段，`main()`中的`sched_init()`函数中会进行定时器初始化，设置10ms定时时间以及时钟中断入口`timer_interrupt -> do_timer`


CPU是分时切片给不同进程调度使用。每个进程都有一个`counter`，同时系统有定时器，有专门的定时器芯片，每间隔一定时间10ms，都会触发中断，调用`do_timer()`：
```c++
void do_timer(long cpl)
{
	// ...
	/* 当前任务时间片未用完，counter--，返回 */
	if ((--current->counter)>0) return;

	// 时间片耗尽，counter置0
	current->counter=0;
	/* 内核态执行不依赖时间片触发调度 */
	if (!cpl) return;
	schedule(); // 触发调度，调度器选择一个新的任务运行
}
```
具体调度处理函数`schedule()`如下：
```c++
/*
 * schedule() 是调度函数，采用基于 counter 的时间片轮转：
 * 每次选择 state==TASK_RUNNING 且剩余时间片 counter 最大的任务。
 * 若所有可运行任务的 counter 都为 0，则按 priority 重新计算时间片。
 * task[0] 是 idle 任务：不能被杀死，也不能睡眠，其 state 不参与调度判断。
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
```

`swtich_to`是一段汇编代码，核心是由CPU硬件完成任务切换。80386的任务切换是硬件指令级支持的。
```c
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
```

整个进程切换过程，并非是原子的，Linux内核需要保证切换过程不再发生调度。现代Linux已不再采用TSS硬件切换，改为存软件切换，切换期间禁止再次调度。以此保证正确性，保证切换过程不被打断。