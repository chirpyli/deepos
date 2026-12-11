#ifndef _FCNTL_H
#define _FCNTL_H

#include <sys/types.h>

/*
 * 文件控制头文件：定义 open() 和 fcntl() 系统调用所使用的文件访问标志和命令。
 * 注意：文件锁功能在本内核中尚未实现；NOCTTY、NDELAY 也尚未实现。
 */

/* open/fcntl - NOCTTY, NDELAY 尚未实现 */
#define O_ACCMODE	00003 // 存取方式屏蔽码，用于取出 O_RDONLY/O_WRONLY/O_RDWR
#define O_RDONLY	   00 // 以只读方式打开
#define O_WRONLY	   01 // 以只写方式打开
#define O_RDWR		   02 // 以读写方式打开
#define O_CREAT		00100	/* not fcntl */ // 若文件不存在则创建之
#define O_EXCL		00200	/* not fcntl */ // 与 O_CREAT 合用，文件已存在则出错
#define O_NOCTTY	00400	/* not fcntl */ // 若文件是终端则不作为控制终端
#define O_TRUNC		01000	/* not fcntl */ // 打开时把文件截断为 0 长度
#define O_APPEND	02000 // 写操作追加到文件末尾
#define O_NONBLOCK	04000	/* not fcntl */ // 以非阻塞方式打开
#define O_NDELAY	O_NONBLOCK // 同 O_NONBLOCK

/* fcntl 命令定义。注意：当前不支持文件锁，其他一些功能也没有真正测试过。 */
#define F_DUPFD		0	/* dup */        // 复制文件描述符
#define F_GETFD		1	/* get f_flags */ // 取文件描述符标志
#define F_SETFD		2	/* set f_flags */ // 设置文件描述符标志
#define F_GETFL		3	/* more flags (cloexec) */ // 取文件状态标志
#define F_SETFL		4 // 设置文件状态标志
#define F_GETLK		5	/* not implemented */ // 取文件锁（未实现）
#define F_SETLK		6 // 设置文件锁（未实现）
#define F_SETLKW	7 // 设置文件锁，等待（未实现）

/* 用于 F_GETFL / F_SETFL：执行时关闭标志，实际最低位为 1 即表示 */
#define FD_CLOEXEC	1	/* actually anything with low bit set goes */

/* 文件锁类型：这些是 POSIX 要求的功能，但本内核在任何层次上都未实现。 */
#define F_RDLCK		0 // 读锁
#define F_WRLCK		1 // 写锁
#define F_UNLCK		2 // 解锁

/* 文件锁结构：同样未实现，仅作声明备用 */
struct flock {
	short l_type;   // 锁类型：F_RDLCK/F_WRLCK/F_UNLCK
	short l_whence; // 锁起始位置的基准（类似 lseek 的 whence）
	off_t l_start;  // 锁区域起始偏移
	off_t l_len;    // 锁区域长度
	pid_t l_pid;    // 持有锁的进程 pid
};

extern int creat(const char * filename,mode_t mode); // 创建文件
extern int fcntl(int fildes,int cmd, ...);           // 文件控制
extern int open(const char * filename, int flags, ...); // 打开文件

#endif
