#ifndef _SYS_WAIT_H
#define _SYS_WAIT_H

#include <sys/types.h>

#define _LOW(v)		( (v) & 0377)
#define _HIGH(v)	( ((v) >> 8) & 0377)

/* waitpid 的选项：本内核不支持 WUNTRACED */
#define WNOHANG		1 // 若没有子进程退出则立即返回，不挂起调用进程
#define WUNTRACED	2 // 若子进程停止也返回其状态（本内核不支持）

#define WIFEXITED(s)	(!((s)&0xFF)
#define WIFSTOPPED(s)	(((s)&0xFF)==0x7F)
#define WEXITSTATUS(s)	(((s)>>8)&0xFF)
#define WTERMSIG(s)	((s)&0x7F)
#define WSTOPSIG(s)	(((s)>>8)&0xFF)
#define WIFSIGNALED(s)	(((unsigned int)(s)-1 & 0xFFFF) < 0xFF)

pid_t wait(int *stat_loc); // 等待任一子进程终止，状态存入 stat_loc
pid_t waitpid(pid_t pid, int *stat_loc, int options); // 等待 pid 指定的子进程终止

#endif
