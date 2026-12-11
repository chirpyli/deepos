/*
 *  linux/lib/wait.c
 *
 *  (C) 1991  Linus Torvalds
 */

#define __LIBRARY__
#include <unistd.h>   // Linux 标准头文件，定义了各种符号常数和类型，并声明了各种函数；定义 __LIBRARY__ 后还包含系统调用号和内嵌汇编 _syscall 宏
#include <sys/wait.h> // 等待调用头文件，定义系统调用 wait 和 waitpid 及相关常数符号

/**
 * waitpid - 等待指定子进程改变状态
 * @pid: 等待的进程 id 或指定特殊情况的数值
 * @wait_stat: 存放子进程状态信息的地址
 * @options: WNOHANG、WUNTRACED 或 0
 *
 * 该调用通过 _syscall3() 展开，挂起当前进程直到 pid 指定的子进程退出、
 * 收到要求终止该进程的信号，或需要调用信号处理句柄。pid 为 -1 且 options 为 0 时等价于 wait()。
 *
 * Return: 成功返回状态发生变化的子进程 pid；失败置 errno 并返回 -1。
 */
_syscall3(pid_t,waitpid,pid_t,pid,int *,wait_stat,int,options)

/**
 * wait - 等待任一子进程改变状态
 * @wait_stat: 存放子进程状态信息的地址
 *
 * 直接调用 waitpid(-1, wait_stat, 0)，挂起当前进程直到某个子进程退出、
 * 收到要求终止该进程的信号，或需要调用信号处理句柄。
 *
 * Return: 成功返回状态发生变化的子进程 pid；失败置 errno 并返回 -1。
 */
pid_t wait(int * wait_stat)
{
	return waitpid(-1,wait_stat,0);
}
