#ifndef _SYS_STAT_H
#define _SYS_STAT_H

#include <sys/types.h>

/* 文件状态结构：保存 stat()/fstat() 返回的文件属性信息 */
struct stat {
	dev_t	st_dev;    // 文件所在设备的设备号
	ino_t	st_ino;    // 文件的 i 节点号
	umode_t	st_mode;   // 文件类型和访问权限
	nlink_t	st_nlink;  // 文件的硬连接数
	uid_t	st_uid;    // 文件宿主的用户 id
	gid_t	st_gid;    // 文件宿主的组 id
	dev_t	st_rdev;   // 若是设备文件，则为设备号
	off_t	st_size;   // 文件大小（字节数）
	time_t	st_atime;  // 文件最后一次访问时间
	time_t	st_mtime;  // 文件最后一次修改时间
	time_t	st_ctime;  // 文件状态最后一次改变时间
};

#define S_IFMT  00170000 // 文件类型屏蔽码
#define S_IFREG  0100000 // 普通文件
#define S_IFBLK  0060000 // 块设备文件
#define S_IFDIR  0040000 // 目录文件
#define S_IFCHR  0020000 // 字符设备文件
#define S_IFIFO  0010000 // 命名管道（FIFO）文件
#define S_ISUID  0004000 // 执行时设置用户 id
#define S_ISGID  0002000 // 执行时设置组 id
#define S_ISVTX  0001000 // 粘滞位

#define S_ISREG(m)	(((m) & S_IFMT) == S_IFREG) // 是普通文件
#define S_ISDIR(m)	(((m) & S_IFMT) == S_IFDIR) // 是目录文件
#define S_ISCHR(m)	(((m) & S_IFMT) == S_IFCHR) // 是字符设备文件
#define S_ISBLK(m)	(((m) & S_IFMT) == S_IFBLK) // 是块设备文件
#define S_ISFIFO(m)	(((m) & S_IFMT) == S_IFIFO) // 是命名管道文件

#define S_IRWXU 00700 // 文件宿主读写执行权限
#define S_IRUSR 00400 // 宿主读权限
#define S_IWUSR 00200 // 宿主写权限
#define S_IXUSR 00100 // 宿主执行权限

#define S_IRWXG 00070 // 同组用户读写执行权限
#define S_IRGRP 00040 // 同组读权限
#define S_IWGRP 00020 // 同组写权限
#define S_IXGRP 00010 // 同组执行权限

#define S_IRWXO 00007 // 其他用户读写执行权限
#define S_IROTH 00004 // 其他用户读权限
#define S_IWOTH 00002 // 其他用户写权限
#define S_IXOTH 00001 // 其他用户执行权限

extern int chmod(const char *_path, mode_t mode); // 改变文件权限
extern int fstat(int fildes, struct stat *stat_buf); // 取已打开文件的状态信息
extern int mkdir(const char *_path, mode_t mode); // 建立目录
extern int mkfifo(const char *_path, mode_t mode); // 建立命名管道文件
extern int stat(const char *filename, struct stat *stat_buf); // 取文件状态信息
extern mode_t umask(mode_t mask); // 设置文件权限掩码

#endif
