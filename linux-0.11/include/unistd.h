/*
 * 标准符号常数和类型头文件：定义了很多常数、类型以及一些函数声明。
 * 如果在程序中定义了符号 __LIBRARY__，本文件还会包含内核系统调用号
 * 和内嵌汇编宏 _syscall0() ~ _syscall3()，供 lib/ 目录下的库函数使用。
 */
#ifndef _UNISTD_H
#define _UNISTD_H

/* 好了，这可能是个玩笑，但我正在着手处理 */
#define _POSIX_VERSION 198808L // 本系统符合的 POSIX 标准版本号（1988 年 8 月）

#define _POSIX_CHOWN_RESTRICTED	/* only root can do a chown (I think..) */ // chown 受权限限制，只有超级用户可执行
#define _POSIX_NO_TRUNC		/* no pathname truncation (but see in kernel) */ // 过长的路径名将出错而不自动截断（但请看内核代码）
#define _POSIX_VDISABLE '\0'	/* character to disable things like ^C */ // 用于禁止类似 ^C 功能的字符
/*#define _POSIX_SAVED_IDS */	/* we'll get to this yet */ // 每个进程保存的设置用户/组 id，我们将着手处理
/*#define _POSIX_JOB_CONTROL */	/* we aren't there quite yet. Soon hopefully */ // 系统支持作业控制，目前尚未支持，希望很快实现

#define STDIN_FILENO	0 // 标准输入文件描述符
#define STDOUT_FILENO	1 // 标准输出文件描述符
#define STDERR_FILENO	2 // 标准出错文件描述符

#ifndef NULL
#define NULL    ((void *)0)
#endif

/* access：以下符号常数用于 access() 函数，检测文件访问权限 */
#define F_OK	0 // 检测文件是否存在
#define X_OK	1 // 检测是否可执行（搜索）
#define W_OK	2 // 检测是否可写
#define R_OK	4 // 检测是否可读

/* lseek：以下符号常数用于 lseek() 和 fcntl() 函数，指定文件指针重定位方式 */
#define SEEK_SET	0 // 把文件读写指针设置为从文件开头算起的偏移值
#define SEEK_CUR	1 // 把文件读写指针设置为当前值加上偏移值
#define SEEK_END	2 // 把文件读写指针设置为文件长度加上偏移值

/* _SC 表示系统配置（System Configuration），用于 sysconf() 函数，我们很少使用 */
#define _SC_ARG_MAX		1 // 最大变量数（参数长度上限）
#define _SC_CHILD_MAX		2 // 每个用户的子进程最大数
#define _SC_CLOCKS_PER_SEC	3 // 每秒时钟滴答数
#define _SC_NGROUPS_MAX		4 // 最大组数
#define _SC_OPEN_MAX		5 // 最大打开文件数
#define _SC_JOB_CONTROL		6 // 是否支持作业控制
#define _SC_SAVED_IDS		7 // 是否保存标识符
#define _SC_VERSION		8 // 系统版本

/* 更多（可能的）可配置参数，现用于路径名，供 pathconf() 函数使用 */
#define _PC_LINK_MAX		1 // 最大连接数
#define _PC_MAX_CANON		2 // 规范输入行最大长度
#define _PC_MAX_INPUT		3 // 最大输入长度
#define _PC_NAME_MAX		4 // 文件名最大长度
#define _PC_PATH_MAX		5 // 路径名最大长度
#define _PC_PIPE_BUF		6 // 管道缓冲大小
#define _PC_NO_TRUNC		7 // 文件名不截断
#define _PC_VDISABLE		8 // 终端专用字符的禁止值
#define _PC_CHOWN_RESTRICTED	9 // chown 是否受权限限制

#include <sys/stat.h>
#include <sys/times.h>
#include <sys/utsname.h>
#include <utime.h>

#ifdef __LIBRARY__

#define __NR_setup	0	/* used only by init, to get system going */ // 仅由 init 使用，用于启动系统
#define __NR_exit	1 // 终止进程
#define __NR_fork	2 // 创建新进程
#define __NR_read	3 // 从文件/设备读数据
#define __NR_write	4 // 向文件/设备写数据
#define __NR_open	5 // 打开文件
#define __NR_close	6 // 关闭文件
#define __NR_waitpid	7 // 等待指定子进程终止
#define __NR_creat	8 // 创建文件
#define __NR_link	9 // 建立文件硬连接
#define __NR_unlink	10 // 删除文件连接
#define __NR_execve	11 // 加载并执行程序
#define __NR_chdir	12 // 改变当前工作目录
#define __NR_time	13 // 读取当前时间
#define __NR_mknod	14 // 建立文件节点（设备/特殊文件）
#define __NR_chmod	15 // 改变文件权限
#define __NR_chown	16 // 改变文件宿主
#define __NR_break	17 // 改变数据段末地址（旧式）
#define __NR_stat	18 // 取文件状态信息
#define __NR_lseek	19 // 重定位文件读写指针
#define __NR_getpid	20 // 取进程标识符 pid
#define __NR_mount	21 // 安装文件系统
#define __NR_umount	22 // 卸载文件系统
#define __NR_setuid	23 // 设置用户标识
#define __NR_getuid	24 // 取用户标识
#define __NR_stime	25 // 设置系统时间
#define __NR_ptrace	26 // 进程跟踪调试
#define __NR_alarm	27 // 设置闹钟定时器
#define __NR_fstat	28 // 取已打开文件的状态信息
#define __NR_pause	29 // 暂停进程直到收到信号
#define __NR_utime	30 // 设置文件访问和修改时间
#define __NR_stty	31 // 设置终端参数（未实现）
#define __NR_gtty	32 // 读取终端参数（未实现）
#define __NR_access	33 // 检查文件访问权限
#define __NR_nice	34 // 改变进程优先级
#define __NR_ftime	35 // 读取时间（未实现）
#define __NR_sync	36 // 同步缓冲区数据到磁盘
#define __NR_kill	37 // 向进程发送信号
#define __NR_rename	38 // 重命名文件
#define __NR_mkdir	39 // 建立目录
#define __NR_rmdir	40 // 删除目录
#define __NR_dup	41 // 复制文件描述符
#define __NR_pipe	42 // 建立管道
#define __NR_times	43 // 取进程运行时间
#define __NR_prof	44 // 性能剖析（未实现）
#define __NR_brk	45 // 改变数据段大小
#define __NR_setgid	46 // 设置组标识
#define __NR_getgid	47 // 取组标识
#define __NR_signal	48 // 设置信号处理方式
#define __NR_geteuid	49 // 取有效用户标识
#define __NR_getegid	50 // 取有效组标识
#define __NR_acct	51 // 启用/关闭进程记账（未实现）
#define __NR_phys	52 // 取物理内存信息（未实现）
#define __NR_lock	53 // 文件加锁（未实现）
#define __NR_ioctl	54 // 设备输入输出控制
#define __NR_fcntl	55 // 文件控制
#define __NR_mpx	56 // 多路复用（未实现）
#define __NR_setpgid	57 // 设置进程组标识
#define __NR_ulimit	58 // 设置资源限制（未实现）
#define __NR_uname	59 // 取系统名称信息
#define __NR_umask	60 // 设置文件权限掩码
#define __NR_chroot	61 // 改变根目录
#define __NR_ustat	62 // 取文件系统统计（未实现）
#define __NR_dup2	63 // 复制文件描述符到指定号
#define __NR_getppid	64 // 取父进程标识符
#define __NR_getpgrp	65 // 取当前进程组号
#define __NR_setsid	66 // 创建新会话
#define __NR_sigaction	67 // 设置信号处理动作
#define __NR_sgetmask	68 // 取当前信号屏蔽码
#define __NR_ssetmask	69 // 设置信号屏蔽码
#define __NR_setreuid	70 // 设置实际/有效用户标识
#define __NR_setregid	71 // 设置实际/有效组标识

/* 以下宏用于生成没有参数的系统调用函数：执行 int 0x80，eax 传功能号并返回结果，
   返回值非负则强转为 type 返回，否则取负存入 errno 并返回 -1。 */
#define _syscall0(type,name) \
type name(void) \
{ \
long __res; \
__asm__ volatile ("int $0x80" \
	: "=a" (__res) \
	: "0" (__NR_##name)); \
if (__res >= 0) \
	return (type) __res; \
errno = -__res; \
return -1; \
}

/* 生成带 1 个参数的系统调用：参数 a 通过 ebx 传递。 */
#define _syscall1(type,name,atype,a) \
type name(atype a) \
{ \
long __res; \
__asm__ volatile ("int $0x80" \
	: "=a" (__res) \
	: "0" (__NR_##name),"b" ((long)(a))); \
if (__res >= 0) \
	return (type) __res; \
errno = -__res; \
return -1; \
}

/* 生成带 2 个参数的系统调用：参数 a、b 分别通过 ebx、ecx 传递。 */
#define _syscall2(type,name,atype,a,btype,b) \
type name(atype a,btype b) \
{ \
long __res; \
__asm__ volatile ("int $0x80" \
	: "=a" (__res) \
	: "0" (__NR_##name),"b" ((long)(a)),"c" ((long)(b))); \
if (__res >= 0) \
	return (type) __res; \
errno = -__res; \
return -1; \
}

/* 生成带 3 个参数的系统调用：参数 a、b、c 分别通过 ebx、ecx、edx 传递。 */
#define _syscall3(type,name,atype,a,btype,b,ctype,c) \
type name(atype a,btype b,ctype c) \
{ \
long __res; \
__asm__ volatile ("int $0x80" \
	: "=a" (__res) \
	: "0" (__NR_##name),"b" ((long)(a)),"c" ((long)(b)),"d" ((long)(c))); \
if (__res>=0) \
	return (type) __res; \
errno=-__res; \
return -1; \
}

#endif /* __LIBRARY__ */

extern int errno; // 出错号变量，定义在 lib/errno.c 中

/* 以下为系统函数调用原型声明 */
int access(const char * filename, mode_t mode);
int acct(const char * filename);
int alarm(int sec);
int brk(void * end_data_segment);
void * sbrk(ptrdiff_t increment);
int chdir(const char * filename);
int chmod(const char * filename, mode_t mode);
int chown(const char * filename, uid_t owner, gid_t group);
int chroot(const char * filename);
int close(int fildes);
int creat(const char * filename, mode_t mode);
int dup(int fildes);
int execve(const char * filename, char ** argv, char ** envp);
int execv(const char * pathname, char ** argv);
int execvp(const char * file, char ** argv);
int execl(const char * pathname, char * arg0, ...);
int execlp(const char * file, char * arg0, ...);
int execle(const char * pathname, char * arg0, ...);
volatile void exit(int status);
volatile void _exit(int status);
int fcntl(int fildes, int cmd, ...);
int fork(void);
int getpid(void);
int getuid(void);
int geteuid(void);
int getgid(void);
int getegid(void);
int ioctl(int fildes, int cmd, ...);
int kill(pid_t pid, int signal);
int link(const char * filename1, const char * filename2);
int lseek(int fildes, off_t offset, int origin);
int mknod(const char * filename, mode_t mode, dev_t dev);
int mount(const char * specialfile, const char * dir, int rwflag);
int nice(int val);
int open(const char * filename, int flag, ...);
int pause(void);
int pipe(int * fildes);
int read(int fildes, char * buf, off_t count);
int setpgrp(void);
int setpgid(pid_t pid,pid_t pgid);
int setuid(uid_t uid);
int setgid(gid_t gid);
void (*signal(int sig, void (*fn)(int)))(int);
int stat(const char * filename, struct stat * stat_buf);
int fstat(int fildes, struct stat * stat_buf);
int stime(time_t * tptr);
int sync(void);
time_t time(time_t * tloc);
time_t times(struct tms * tbuf);
int ulimit(int cmd, long limit);
mode_t umask(mode_t mask);
int umount(const char * specialfile);
int uname(struct utsname * name);
int unlink(const char * filename);
int ustat(dev_t dev, struct ustat * ubuf);
int utime(const char * filename, struct utimbuf * times);
pid_t waitpid(pid_t pid,int * wait_stat,int options);
pid_t wait(int * wait_stat);
int write(int fildes, const char * buf, off_t count);
int dup2(int oldfd, int newfd);
int getppid(void);
pid_t getpgrp(void);
pid_t setsid(void);

#endif
