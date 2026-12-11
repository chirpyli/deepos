/*
 *  linux/kernel/sys.c
 *
 *  (C) 1991  Linus Torvalds
 */
/*
 * 中文说明：本文件实现若干杂项系统调用。尚未实现的功能统一返回 -ENOSYS。
 * 涉及用户/组 ID（uid/gid、ruid/rgid、euid/egid、suid/sgid）以及
 * 进程 ID、进程组 ID 和会话 ID 的语义，可参见《完全注释》8.11 节。
 */

#include <errno.h>

#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/kernel.h>
#include <asm/segment.h>
#include <sys/times.h>
#include <sys/utsname.h>

/**
 * sys_ftime - ftime 系统调用，取日期和时间
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_ftime()
{
	return -ENOSYS;
}

/**
 * sys_break - break 系统调用，设置数据段终点
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_break()
{
	return -ENOSYS;
}

/**
 * sys_ptrace - ptrace 系统调用，供父进程跟踪/调试子进程
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_ptrace()
{
	return -ENOSYS;
}

/**
 * sys_stty - stty 系统调用，设置终端行规程参数
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_stty()
{
	return -ENOSYS;
}

/**
 * sys_gtty - gtty 系统调用，读取终端行规程参数
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_gtty()
{
	return -ENOSYS;
}

/**
 * sys_rename - rename 系统调用，修改文件名
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_rename()
{
	return -ENOSYS;
}

/**
 * sys_prof - prof 系统调用，执行剖面统计
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_prof()
{
	return -ENOSYS;
}

/**
 * sys_setregid - 设置真实组 ID 和有效组 ID
 * @rgid: 新的真实组 ID；小于等于 0 时不修改
 * @egid: 新的有效组 ID；小于等于 0 时不修改
 *
 * 只有超级用户，或新值与当前 gid/egid/sgid 之一相等时才允许修改。
 *
 * Return: 成功返回 0；权限不足返回 -EPERM。
 */
int sys_setregid(int rgid, int egid)
{
	if (rgid>0) {
		if ((current->gid == rgid) || 
		    suser())
			current->gid = rgid;
		else
			return(-EPERM);
	}
	if (egid>0) {
		if ((current->gid == egid) ||
		    (current->egid == egid) ||
		    (current->sgid == egid) ||
		    suser())
			current->egid = egid;
		else
			return(-EPERM);
	}
	return 0;
}

/**
 * sys_setgid - setgid 系统调用，同时设置真实组和有效组 ID
 * @gid: 新的组 ID
 *
 * 调用 sys_setregid() 把 rgid 和 egid 都设为 gid。
 *
 * Return: 成功返回 0；权限不足返回 -EPERM。
 */
int sys_setgid(int gid)
{
	return(sys_setregid(gid, gid));
}

/**
 * sys_acct - acct 系统调用，开启或关闭进程记账
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_acct()
{
	return -ENOSYS;
}

/**
 * sys_phys - phys 系统调用，把进程映射到物理内存
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_phys()
{
	return -ENOSYS;
}

/**
 * sys_lock - lock 系统调用，锁定进程在内存中
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_lock()
{
	return -ENOSYS;
}

/**
 * sys_mpx - mpx 系统调用，多执行环境相关调用
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_mpx()
{
	return -ENOSYS;
}

/**
 * sys_ulimit - ulimit 系统调用，设置用户资源限制
 *
 * 本内核版本尚未实现该函数。
 *
 * Return: 始终返回 -ENOSYS。
 */
int sys_ulimit()
{
	return -ENOSYS;
}

/**
 * sys_time - 返回当前 UNIX 时间
 * @tloc: 用户空间中用于接收秒数的缓冲区；为空时不写回
 *
 * 取 CURRENT_TIME；若 tloc 非空，则先验证 4 字节可写，再把秒数写入用户空间。
 *
 * Return: 自 1970-01-01 00:00:00 起的秒数。
 */
int sys_time(long * tloc)
{
	int i;

	i = CURRENT_TIME;
	if (tloc) {
		verify_area(tloc,4);	/* 检查用户空间 4 字节可写 */
		put_fs_long(i,(unsigned long *)tloc);
	}
	return i;
}

/*
 * Unprivileged users may change the real user id to the effective uid
 * or vice versa.
 */
/**
 * sys_setreuid - 设置真实用户 ID 和有效用户 ID
 * @ruid: 新的真实 uid；小于等于 0 时不修改
 * @euid: 新的有效 uid；小于等于 0 时不修改
 *
 * 非特权用户只能在真实 uid 和有效 uid 之间互换；特权用户可任意设置。
 * 按语义，保存的 uid 应被设为新的有效 uid，但本版本代码未显式更新该字段；
 * 修改有效 uid 失败时会恢复已修改的真实 uid。
 *
 * Return: 成功返回 0；权限不足返回 -EPERM。
 */
int sys_setreuid(int ruid, int euid)
{
	int old_ruid = current->uid;
	
	if (ruid>0) {
		if ((current->euid==ruid) ||
                    (old_ruid == ruid) ||
		    suser())
			current->uid = ruid;
		else
			return(-EPERM);
	}
	if (euid>0) {
		if ((old_ruid == euid) ||
                    (current->euid == euid) ||
		    suser())
			current->euid = euid;
		else {
			current->uid = old_ruid;
			return(-EPERM);
		}
	}
	return 0;
}

/**
 * sys_setuid - setuid 系统调用，同时设置真实和有效 uid
 * @uid: 新的用户 ID
 *
 * 调用 sys_setreuid() 把 ruid 和 euid 都设为 uid。
 *
 * Return: 成功返回 0；权限不足返回 -EPERM。
 */
int sys_setuid(int uid)
{
	return(sys_setreuid(uid, uid));
}

/**
 * sys_stime - 设置系统开机时间
 * @tptr: 用户空间中存放 UNIX 秒数的指针
 *
 * 只有超级用户可以调用。读取用户空间给出的 UNIX 秒数，减去已运行的
 * jiffies/HZ 后作为 startup_time。
 *
 * Return: 成功返回 0；非超级用户返回 -EPERM。
 */
int sys_stime(long * tptr)
{
	if (!suser())
		return -EPERM;
	startup_time = get_fs_long((unsigned long *)tptr) - jiffies/HZ;
	return 0;
}

/**
 * sys_times - 获取进程累计时间
 * @tbuf: 用户空间的 tms 结构指针；为空时不写回
 *
 * 把当前进程的用户态/内核态累计时间，以及已退出子进程的对应时间写入 tbuf。
 *
 * Return: 系统启动以来的 jiffies 数。
 */
int sys_times(struct tms * tbuf)
{
	if (tbuf) {
		verify_area(tbuf,sizeof *tbuf);
		put_fs_long(current->utime,(unsigned long *)&tbuf->tms_utime);
		put_fs_long(current->stime,(unsigned long *)&tbuf->tms_stime);
		put_fs_long(current->cutime,(unsigned long *)&tbuf->tms_cutime);
		put_fs_long(current->cstime,(unsigned long *)&tbuf->tms_cstime);
	}
	return jiffies;
}

/**
 * sys_brk - 调整进程数据段末址
 * @end_data_seg: 请求的数据段新末址
 *
 * 新值必须不小于代码段末址，且小于堆栈起始地址减去 16KB；满足条件时
 * 更新 current->brk。该调用实际由库函数 brk()/malloc() 使用。
 *
 * Return: 更新后的 current->brk。
 */
int sys_brk(unsigned long end_data_seg)
{
	if (end_data_seg >= current->end_code &&
	    end_data_seg < current->start_stack - 16384)
		current->brk = end_data_seg;
	return current->brk;
}

/*
 * This needs some heave checking ...
 * I just haven't get the stomach for it. I also don't fully
 * understand sessions/pgrp etc. Let somebody who does explain it.
 */
/**
 * sys_setpgid - 设置指定进程的进程组 ID
 * @pid: 目标进程 pid；为 0 时使用当前进程 pid
 * @pgid: 新的进程组 ID；为 0 时使用当前进程 pid
 *
 * 目标进程不能是会话首进程，且必须与调用者属于同一会话。
 *
 * Return: 成功返回 0；权限不足返回 -EPERM；找不到进程返回 -ESRCH。
 */
int sys_setpgid(int pid, int pgid)
{
	int i;

	if (!pid)
		pid = current->pid;
	if (!pgid)
		pgid = current->pid;
	for (i=0 ; i<NR_TASKS ; i++)
		if (task[i] && task[i]->pid==pid) {
			if (task[i]->leader)
				return -EPERM;
			if (task[i]->session != current->session)
				return -EPERM;
			task[i]->pgrp = pgid;
			return 0;
		}
	return -ESRCH;
}

/**
 * sys_getpgrp - getpgrp 系统调用
 *
 * 返回当前进程的进程组 ID。
 *
 * Return: 当前进程的 pgrp 字段。
 */
int sys_getpgrp(void)
{
	return current->pgrp;
}

/**
 * sys_setsid - 创建新会话并成为会话首进程
 *
 * 令当前进程的 leader 标志为 1，session、pgrp 均等于 pid，并断开控制终端。
 * 已是会话首进程的非超级用户不能再次调用。
 *
 * Return: 成功返回新的进程组 ID；已是会话首进程的非超级用户返回 -EPERM。
 */
int sys_setsid(void)
{
	if (current->leader && !suser())
		return -EPERM;
	current->leader = 1;
	current->session = current->pgrp = current->pid;
	current->tty = -1;	/* 没有控制终端 */
	return current->pgrp;
}

/**
 * sys_uname - 获取系统名称信息
 * @name: 用户空间 utsname 结构缓冲区指针
 *
 * 把静态 utsname 中的系统名称、节点名、发行版、版本和机器类型逐字节复制到
 * 用户空间。name 为空时返回错误。
 *
 * Return: 成功返回 0；name 为空返回 -ERROR。
 */
int sys_uname(struct utsname * name)
{
	static struct utsname thisname = {
		"linux .0","nodename","release ","version ","machine "
	};
	int i;

	if (!name) return -ERROR;
	verify_area(name,sizeof *name);
	for(i=0;i<sizeof *name;i++)
		put_fs_byte(((char *) &thisname)[i],i+(char *) name);
	return 0;
}

/**
 * sys_umask - 设置文件创建屏蔽位
 * @mask: 新的屏蔽位，仅低 9 位（0777）有效
 *
 * 把当前进程的 umask 设为 mask & 0777。
 *
 * Return: 设置前的 umask。
 */
int sys_umask(int mask)
{
	int old = current->umask;

	current->umask = mask & 0777;
	return (old);
}
