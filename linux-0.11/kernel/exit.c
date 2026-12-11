/*
 *  linux/kernel/exit.c
 *
 *  (C) 1991  Linus Torvalds
 */
/*
 * 中文说明：本文件处理进程终止和退出相关事务，包括释放进程、向进程/进程组
 * 发信号、exit 系统调用以及 waitpid 等待子进程退出等。
 */

#include <errno.h>
#include <signal.h>
#include <sys/wait.h>

#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/tty.h>
#include <asm/segment.h>

int sys_pause(void);	/* 把当前进程置为可中断等待状态 */
int sys_close(int fd);	/* 关闭指定文件描述符 */

/**
 * release - 释放进程占用的任务表项和 task_struct 内存页
 * @p: 要释放的进程描述符指针；为空时直接返回
 *
 * 在 task[] 中查找 p，清空对应表项并释放其所在页，然后调用 schedule() 让出 CPU。
 * 若 p 非空却不在任务表中，则调用 panic() 报告内核错误。
 */
void release(struct task_struct * p)
{
	int i;

	if (!p)
		return;
	for (i=1 ; i<NR_TASKS ; i++)
		if (task[i]==p) {
			task[i]=NULL;	/* 清空任务表项 */
			free_page((long)p);	/* 释放进程结构所在页 */
			schedule();	/* 让出 CPU，重新调度 */
			return;
		}
	panic("trying to release non-existent task");
}

/**
 * send_sig - 向指定进程发送信号
 * @sig: 要发送的信号编号，必须在 1..32 之间
 * @p: 目标进程的 task_struct 指针
 * @priv: 非零表示调用者具有特权，跳过权限检查
 *
 * 检查信号编号和目标进程；权限允许时在 p->signal 位图中置位对应信号。
 *
 * Return: 成功返回 0；参数非法返回 -EINVAL；权限不足返回 -EPERM。
 */
static inline int send_sig(long sig,struct task_struct * p,int priv)
{
	if (!p || sig<1 || sig>32)
		return -EINVAL;
	if (priv || (current->euid==p->euid) || suser())
		p->signal |= (1<<(sig-1));	/* 在信号位图中置位 */
	else
		return -EPERM;
	return 0;
}

/**
 * kill_session - 向同一会话的所有进程发送 SIGHUP
 *
 * 从任务数组末尾向前遍历，跳过 0 号任务，为每个 session 与当前进程相同的
 * 进程置位 SIGHUP 信号。
 */
static void kill_session(void)
{
	struct task_struct **p = NR_TASKS + task;
	
	/* 从任务数组末尾向前遍历，跳过 0 号任务。 */
	while (--p > &FIRST_TASK) {
		if (*p && (*p)->session == current->session)
			(*p)->signal |= 1<<(SIGHUP-1);	/* 发送挂断信号 */
	}
}

/*
 * XXX need to check permissions needed to send signals to process
 * groups, etc. etc.  kill() permissions semantics are tricky!
 */
/**
 * sys_kill - 向单个进程或进程组发送信号
 * @pid: 目标进程标识：0 为当前进程组，>0 为指定 pid，-1 为所有进程，<-1 为进程组 -pid
 * @sig: 要发送的信号编号
 *
 * 按 pid 的取值扫描任务数组并调用 send_sig()。本版本对进程组发送信号时
 * 直接允许，权限语义还不完善，返回扫描过程中遇到的最后一个错误码。
 *
 * Return: 成功返回 0；否则返回最后一个错误码。
 */
int sys_kill(int pid,int sig)
{
	struct task_struct **p = NR_TASKS + task;
	int err, retval = 0;

	if (!pid) while (--p > &FIRST_TASK) {
		if (*p && (*p)->pgrp == current->pid) 
			if (err=send_sig(sig,*p,1))
				retval = err;
	} else if (pid>0) while (--p > &FIRST_TASK) {
		if (*p && (*p)->pid == pid) 
			if (err=send_sig(sig,*p,0))
				retval = err;
	} else if (pid == -1) while (--p > &FIRST_TASK)
		if (err = send_sig(sig,*p,0))
			retval = err;
	else while (--p > &FIRST_TASK)
		if (*p && (*p)->pgrp == -pid)
			if (err = send_sig(sig,*p,0))
				retval = err;
	return retval;	/* 返回最后一个错误码，成功则为 0 */
}

/**
 * tell_father - 通知父进程其子进程已退出
 * @pid: 父进程的 pid；为 0 时不做通知
 *
 * 在任务表中查找 pid 对应的父进程并置位 SIGCHLD。若找不到父进程，
 * 打印错误信息并释放当前进程；按 POSIX 应交给 1 号进程接管。
 */
static void tell_father(int pid)
{
	int i;

	if (pid)
		for (i=0;i<NR_TASKS;i++) {
			if (!task[i])
				continue;
			if (task[i]->pid != pid)
				continue;
			task[i]->signal |= (1<<(SIGCHLD-1));	/* 通知父进程 */
			return;
		}
/* if we don't find any fathers, we just release ourselves */
/* This is not really OK. Must change it to make father 1 */
	printk("BAD BAD - no father found\n\r");
	release(current);
}

/**
 * do_exit - 执行进程退出的核心处理
 * @code: 保存到 task_struct 中的退出码
 *
 * 释放代码段和数据段页表，关闭所有打开文件，放弃目录和可执行文件引用，
 * 处理会话、协处理器和子进程关系，最后置为 TASK_ZOMBIE 并通知父进程。
 *
 * Return: 正常情况下不会再返回；为满足编译器要求返回 -1。
 */
int do_exit(long code)
{
	int i;

	/* 释放当前进程代码段和数据段占用的页表。 */
	free_page_tables(get_base(current->ldt[1]),get_limit(0x0f));
	free_page_tables(get_base(current->ldt[2]),get_limit(0x17));
	/* 把子进程交给 1 号进程；若子进程已是僵尸，则通知 1 号进程回收。 */
	for (i=0 ; i<NR_TASKS ; i++)
		if (task[i] && task[i]->father == current->pid) {
			task[i]->father = 1;
			if (task[i]->state == TASK_ZOMBIE)
				/* assumption task[1] is always init */
				(void) send_sig(SIGCHLD, task[1], 1);
		}
	/* 关闭当前进程打开的所有文件。 */
	for (i=0 ; i<NR_OPEN ; i++)
		if (current->filp[i])
			sys_close(i);
	/* 释放当前目录、根目录和可执行文件的 i 节点引用。 */
	iput(current->pwd);
	current->pwd=NULL;
	iput(current->root);
	current->root=NULL;
	iput(current->executable);
	current->executable=NULL;
	/* 若是会话首进程且控制终端存在，释放该终端的进程组。 */
	if (current->leader && current->tty >= 0)
		tty_table[current->tty].pgrp = 0;
	/* 若当前进程上次使用了协处理器，清除标记。 */
	if (last_task_used_math == current)
		last_task_used_math = NULL;
	/* 会话首进程退出时，向同一会话的所有进程发送 SIGHUP。 */
	if (current->leader)
		kill_session();
	/* 标记为僵尸，保存退出码，通知父进程后重新调度。 */
	current->state = TASK_ZOMBIE;
	current->exit_code = code;
	tell_father(current->father);
	schedule();
	return (-1);	/* just to suppress warnings */
}

/**
 * sys_exit - exit 系统调用入口
 * @error_code: 进程提供的退出码
 *
 * 只保留错误码低 8 位，并左移 8 位作为 wait() 可见的退出状态，然后调用 do_exit()。
 *
 * Return: 正常情况下不会返回。
 */
int sys_exit(int error_code)
{
	return do_exit((error_code&0xff)<<8);
}

/**
 * sys_waitpid - 等待指定的子进程退出或停止
 * @pid: >0 等待指定子进程，0 等待同进程组子进程，-1 等待任意子进程，<-1 等待进程组 -pid 中的子进程
 * @stat_addr: 用户空间中用于接收子进程退出状态的缓冲区
 * @options: WNOHANG 表示无可等待状态立即返回，WUNTRACED 表示也报告被停止的子进程
 *
 * 先验证用户空间状态缓冲区可写，再从后向前扫描任务数组，按 pid 和 options
 * 筛选当前进程的子进程。找到僵尸子进程后累计其时间、保存退出码并释放它；
 * 若只有仍在运行或睡眠的子进程，则按 WNOHANG 决定立即返回还是阻塞等待 SIGCHLD。
 *
 * Return: 成功返回子进程 pid；WNOHANG 且无可用状态时返回 0；被其他信号打断返回 -EINTR；
 * 找不到符合条件的子进程返回 -ECHILD。
 */
int sys_waitpid(pid_t pid,unsigned long * stat_addr, int options)
{
	int flag, code;	/* flag 表示是否找到了符合条件的子进程 */
	struct task_struct ** p;

	/* 先检查用户空间状态缓冲区的 4 字节是否可写。 */
	verify_area(stat_addr,4);
repeat:
	flag=0;
	/* 从后向前扫描任务数组，跳过空项、自身和非当前进程的子进程。 */
	for(p = &LAST_TASK ; p > &FIRST_TASK ; --p) {
		if (!*p || *p == current)
			continue;
		if ((*p)->father != current->pid)
			continue;
		/* 按 pid 参数筛选子进程。 */
		if (pid>0) {
			if ((*p)->pid != pid)
				continue;
		} else if (!pid) {
			if ((*p)->pgrp != current->pgrp)
				continue;
		} else if (pid != -1) {
			if ((*p)->pgrp != -pid)
				continue;
		}
		/* 根据子进程状态决定返回、继续扫描或阻塞等待。 */
		switch ((*p)->state) {
			/* 子进程被信号停止：只有设置 WUNTRACED 才报告。 */
			case TASK_STOPPED:
				if (!(options & WUNTRACED))
					continue;
				put_fs_long(0x7f,stat_addr);
				return (*p)->pid;
			/* 子进程已是僵尸：累计其时间，保存退出码并释放它。 */
			case TASK_ZOMBIE:
				current->cutime += (*p)->utime;
				current->cstime += (*p)->stime;
				flag = (*p)->pid;
				code = (*p)->exit_code;
				release(*p);
				put_fs_long(code,stat_addr);
				return flag;
			/* 子进程仍在运行或睡眠：标记需要等待。 */
			default:
				flag=1;
				continue;
		}
	}
	if (flag) {
		/* WNOHANG 时不等待，直接返回 0。 */
		if (options & WNOHANG)
			return 0;
		/* 否则睡眠等待子进程发来的 SIGCHLD；被其他信号打断则返回 -EINTR。 */
		current->state=TASK_INTERRUPTIBLE;
		schedule();
		if (!(current->signal &= ~(1<<(SIGCHLD-1))))
			goto repeat;
		else
			return -EINTR;
	}
	return -ECHILD;	/* 没有找到符合条件的子进程 */
}


