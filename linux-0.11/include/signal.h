#ifndef _SIGNAL_H
#define _SIGNAL_H

#include <sys/types.h>

/*
 * 信号头文件：定义内核中使用的所有信号的名称、信号结构以及信号操作函数原型。
 * 信号提供了一种处理异步事件的方法，也被称为软中断：通过向进程发送信号，
 * 可以控制进程的执行状态（暂停、继续或终止）。
 * 其中最重要的函数是改变指定信号处理方式的 signal() 和 sigaction()；
 * 具体函数的实现见 kernel/signal.c。
 * 本内核实现了 POSIX.1 所要求的全部 32 种信号。
 */
typedef int sig_atomic_t;         // 信号原子操作类型
typedef unsigned int sigset_t;		/* 32 bits */ // 信号集类型（32 位）

#define _NSIG             32 // 信号种类数：32 种
#define NSIG		_NSIG // NSIG 即 _NSIG

/* 以下为 Linux 0.11 内核中定义的信号 */
#define SIGHUP		 1 // Hang Up    —— 挂断控制终端或进程
#define SIGINT		 2 // Interrupt  —— 来自键盘的中断（Ctrl-C）
#define SIGQUIT		 3 // Quit       —— 来自键盘的退出（Ctrl-\）
#define SIGILL		 4 // Illegal    —— 非法指令
#define SIGTRAP		 5 // Trap       —— 跟踪断点
#define SIGABRT		 6 // Abort      —— 异常结束
#define SIGIOT		 6 // IOT Trap   —— 同上
#define SIGUNUSED	 7 // Unused     —— 未使用
#define SIGFPE		 8 // FPE        —— 协处理器出错（浮点异常）
#define SIGKILL		 9 // Kill       —— 强迫进程终止（不可忽略）
#define SIGUSR1		10 // User1      —— 用户自定义信号 1
#define SIGSEGV		11 // Segment Violation —— 无效内存引用（段错误）
#define SIGUSR2		12 // User2      —— 用户自定义信号 2
#define SIGPIPE		13 // Pipe       —— 管道写出错，无读者
#define SIGALRM		14 // Alarm      —— 实时定时器报警
#define SIGTERM		15 // Terminate  —— 进程终止
#define SIGSTKFLT	16 // Stack Fault —— 栈出错（协处理器）
#define SIGCHLD		17 // Child      —— 子进程停止或被终止
#define SIGCONT		18 // Continue   —— 恢复进程继续执行
#define SIGSTOP		19 // Stop       —— 停止进程的执行（不可忽略）
#define SIGTSTP		20 // TTY Stop   —— tty 发出停止进程信号，可忽略
#define SIGTTIN		21 // TTY In     —— 后台进程请求输入
#define SIGTTOU		22 // TTY Out    —— 后台进程请求输出

/* Ok, I haven't implemented sigactions, but trying to keep headers POSIX */
#define SA_NOCLDSTOP	1
#define SA_NOMASK	0x40000000
#define SA_ONESHOT	0x80000000

#define SIG_BLOCK          0	/* for blocking signals */
#define SIG_UNBLOCK        1	/* for unblocking signals */
#define SIG_SETMASK        2	/* for setting the signal mask */

#define SIG_DFL		((void (*)(int))0)	/* default signal handling */
#define SIG_IGN		((void (*)(int))1)	/* ignore signal */

struct sigaction {
	void (*sa_handler)(int);
	sigset_t sa_mask;
	int sa_flags;
	void (*sa_restorer)(void);
};

void (*signal(int _sig, void (*_func)(int)))(int);
int raise(int sig);
int kill(pid_t pid, int sig);
int sigaddset(sigset_t *mask, int signo);
int sigdelset(sigset_t *mask, int signo);
int sigemptyset(sigset_t *mask);
int sigfillset(sigset_t *mask);
int sigismember(sigset_t *mask, int signo); /* 1 - is, 0 - not, -1 error */
int sigpending(sigset_t *set);
int sigprocmask(int how, sigset_t *set, sigset_t *oldset);
int sigsuspend(sigset_t *sigmask);
int sigaction(int sig, struct sigaction *act, struct sigaction *oldact);

#endif /* _SIGNAL_H */
