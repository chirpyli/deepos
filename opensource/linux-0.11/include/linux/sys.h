/*
 * 系统调用函数声明及系统调用函数指针表。
 * 表中各项的顺序必须与 include/unistd.h 中系统调用功能号 __NR_xxx 的定义顺序一致，
 * 这样 int 0x80 中断处理时才能根据 eax 中的功能号正确索引到对应的 sys_xxx() 函数。
 */
extern int sys_setup(); // 初始化系统
extern int sys_exit(); // 终止进程
extern int sys_fork(); // 创建进程
extern int sys_read(); // 读文件
extern int sys_write(); // 写文件
extern int sys_open(); // 打开文件
extern int sys_close(); // 关闭文件
extern int sys_waitpid(); // 等待子进程
extern int sys_creat(); // 创建文件
extern int sys_link(); // 建立硬连接
extern int sys_unlink(); // 删除连接
extern int sys_execve(); // 执行程序
extern int sys_chdir(); // 改变工作目录
extern int sys_time(); // 读取时间
extern int sys_mknod(); // 建立节点
extern int sys_chmod(); // 改变权限
extern int sys_chown(); // 改变宿主
extern int sys_break(); // 改变数据段末址
extern int sys_stat(); // 取文件状态
extern int sys_lseek(); // 重定位读写指针
extern int sys_getpid(); // 取进程号
extern int sys_mount(); // 安装文件系统
extern int sys_umount(); // 卸载文件系统
extern int sys_setuid(); // 设置用户标识
extern int sys_getuid(); // 取用户标识
extern int sys_stime(); // 设置系统时间
extern int sys_ptrace(); // 进程跟踪
extern int sys_alarm(); // 设置闹钟
extern int sys_fstat(); // 取已打开文件状态
extern int sys_pause(); // 暂停进程
extern int sys_utime(); // 设置文件时间
extern int sys_stty(); // 设置终端参数（未实现）
extern int sys_gtty(); // 读取终端参数（未实现）
extern int sys_access(); // 检查访问权限
extern int sys_nice(); // 改变优先级
extern int sys_ftime(); // 读取时间（未实现）
extern int sys_sync(); // 同步缓冲区
extern int sys_kill(); // 发送信号
extern int sys_rename(); // 重命名文件
extern int sys_mkdir(); // 建立目录
extern int sys_rmdir(); // 删除目录
extern int sys_dup(); // 复制描述符
extern int sys_pipe(); // 建立管道
extern int sys_times(); // 取进程时间
extern int sys_prof(); // 性能剖析（未实现）
extern int sys_brk(); // 改变数据段大小
extern int sys_setgid(); // 设置组标识
extern int sys_getgid(); // 取组标识
extern int sys_signal(); // 设置信号处理
extern int sys_geteuid(); // 取有效用户标识
extern int sys_getegid(); // 取有效组标识
extern int sys_acct(); // 进程记账（未实现）
extern int sys_phys(); // 取物理内存（未实现）
extern int sys_lock(); // 文件加锁（未实现）
extern int sys_ioctl(); // 设备控制
extern int sys_fcntl(); // 文件控制
extern int sys_mpx(); // 多路复用（未实现）
extern int sys_setpgid(); // 设置进程组
extern int sys_ulimit(); // 资源限制（未实现）
extern int sys_uname(); // 取系统名称
extern int sys_umask(); // 设置权限掩码
extern int sys_chroot(); // 改变根目录
extern int sys_ustat(); // 文件系统统计（未实现）
extern int sys_dup2(); // 复制描述符到指定号
extern int sys_getppid(); // 取父进程号
extern int sys_getpgrp(); // 取进程组号
extern int sys_setsid(); // 创建会话
extern int sys_sigaction(); // 设置信号动作
extern int sys_sgetmask(); // 取信号屏蔽码
extern int sys_ssetmask(); // 设置信号屏蔽码
extern int sys_setreuid(); // 设置实际/有效用户标识
extern int sys_setregid(); // 设置实际/有效组标识

/* 系统调用函数指针表：下标即系统调用号 */
fn_ptr sys_call_table[] = { sys_setup, sys_exit, sys_fork, sys_read,
sys_write, sys_open, sys_close, sys_waitpid, sys_creat, sys_link,
sys_unlink, sys_execve, sys_chdir, sys_time, sys_mknod, sys_chmod,
sys_chown, sys_break, sys_stat, sys_lseek, sys_getpid, sys_mount,
sys_umount, sys_setuid, sys_getuid, sys_stime, sys_ptrace, sys_alarm,
sys_fstat, sys_pause, sys_utime, sys_stty, sys_gtty, sys_access,
sys_nice, sys_ftime, sys_sync, sys_kill, sys_rename, sys_mkdir,
sys_rmdir, sys_dup, sys_pipe, sys_times, sys_prof, sys_brk, sys_setgid,
sys_getgid, sys_signal, sys_geteuid, sys_getegid, sys_acct, sys_phys,
sys_lock, sys_ioctl, sys_fcntl, sys_mpx, sys_setpgid, sys_ulimit,
sys_uname, sys_umask, sys_chroot, sys_ustat, sys_dup2, sys_getppid,
sys_getpgrp, sys_setsid, sys_sigaction, sys_sgetmask, sys_ssetmask,
sys_setreuid,sys_setregid };
