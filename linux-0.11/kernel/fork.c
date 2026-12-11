/*
 *  linux/kernel/fork.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *  'fork.c' contains the help-routines for the 'fork' system call
 * (see also system_call.s), and some misc functions ('verify_area').
 * Fork is rather simple, once you get the hang of it, but the memory
 * management can be a bitch. See 'mm/mm.c': 'copy_page_tables()'
 */
/*
 * 中文说明：本文件提供 fork 系统调用使用的辅助函数，包括查找空任务槽、
 * 复制进程和内存页表，以及用户空间写权限检查。内存管理部分参见 mm/memory.c。
 */
#include <errno.h>

#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/segment.h>
#include <asm/system.h>

extern void write_verify(unsigned long address); /* 页级写保护验证，定义在 mm/memory.c */

long last_pid=0;	/* 最近分配的进程号，由 find_empty_process() 更新 */

/**
 * verify_area - 检查用户空间指定范围是否可写
 * @addr: 用户空间起始地址
 * @size: 要检查的字节数
 *
 * write_verify() 以页为单位工作，因此先把起始地址向下对齐到页边界，
 * 并把长度调整为覆盖完整页数，再逐页检查并在必要时复制写保护页。
 */
void verify_area(void * addr,int size)
{
	unsigned long start;

	start = (unsigned long) addr;
	/* 首地址在页内的偏移计入待检查长度，再把起始地址对齐到页边界。 */
	size += start & 0xfff;
	start &= 0xfffff000;
	/* 加上当前进程数据段基址，得到线性地址。 */
	start += get_base(current->ldt[2]);
	/* 逐页调用 write_verify() 做写前检查。 */
	while (size>0) {
		size -= 4096;
		write_verify(start);
		start += 4096;
	}
}

/**
 * copy_mem - 为新进程复制内存管理信息
 * @nr: 新任务在任务数组中的索引
 * @p: 指向新进程的 task_struct
 *
 * 设置新进程代码段和数据段的基址/长度，复制父进程页表。
 * 本版本要求代码段和数据段重合。
 *
 * Return: 成功返回 0，页表复制失败返回 -ENOMEM。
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
	new_data_base = new_code_base = nr * 0x4000000;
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

/*
 *  Ok, this is the main fork-routine. It copies the system process
 * information (task[nr]) and sets up the necessary registers. It
 * also copies the data segment in it's entirety.
 */
/**
 * copy_process - fork 的主处理函数，创建子进程
 * @nr: find_empty_process() 找到的任务数组索引
 * @ebp: 系统调用压栈的 ebp 寄存器值
 * @edi: 系统调用压栈的 edi 寄存器值
 * @esi: 系统调用压栈的 esi 寄存器值
 * @gs: 系统调用压栈的 gs 段寄存器值
 * @none: 占位参数，对应系统调用返回地址
 * @ebx: 系统调用压栈的 ebx 寄存器值
 * @ecx: 系统调用压栈的 ecx 寄存器值
 * @edx: 系统调用压栈的 edx 寄存器值
 * @fs: 系统调用压栈的 fs 段寄存器值
 * @es: 系统调用压栈的 es 段寄存器值
 * @ds: 系统调用压栈的 ds 段寄存器值
 * @eip: 子进程开始执行时的指令指针
 * @cs: 子进程的代码段选择子
 * @eflags: 子进程的标志寄存器值
 * @esp: 子进程的用户态栈指针
 * @ss: 子进程的栈段选择子
 *
 * 为新进程申请一页存放 task_struct，复制父进程信息，根据压栈的寄存器值
 * 设置子进程 TSS，复制内存页表并增加共享资源引用计数，最后在 GDT 中登记
 * TSS/LDT 描述符并把状态置为 TASK_RUNNING。
 *
 * Return: 父进程中返回子进程 pid，子进程中返回 0；失败返回 -EAGAIN 或 -ENOMEM。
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
	p->pid = last_pid;
	p->father = current->pid;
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

/**
 * find_empty_process - 查找空闲任务槽位并分配进程号
 *
 * 递增 last_pid 并确保其未被占用，然后在 task[] 中从下标 1 开始
 * 查找空闲项（0 号任务保留给系统）。
 *
 * Return: 成功返回任务数组下标；没有空项时返回 -EAGAIN。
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
