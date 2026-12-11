#ifndef _TIMES_H
#define _TIMES_H

#include <sys/types.h>

/* 进程时间结构：记录进程及其子进程的用户态/核心态运行时间 */
struct tms {
	time_t tms_utime;  // 进程用户态运行时间
	time_t tms_stime;  // 进程核心态运行时间
	time_t tms_cutime; // 所有已终止子进程的用户态运行时间之和
	time_t tms_cstime; // 所有已终止子进程的核心态运行时间之和
};

extern time_t times(struct tms * tp); // 取进程运行时间，返回系统启动以来的时钟滴答数

#endif
