#ifndef _SYS_UTSNAME_H
#define _SYS_UTSNAME_H

#include <sys/types.h>

/* 系统名称结构：保存内核名称、网络节点名、发行版本、版本级别和机器类型 */
struct utsname {
	char sysname[9];  // 系统名称（如 Linux）
	char nodename[9]; // 网络节点名（主机名）
	char release[9];  // 操作系统发行版本号
	char version[9];  // 内核版本级别
	char machine[9];  // 机器硬件类型
};

extern int uname(struct utsname * utsbuf); // 取系统名称信息，存入 utsbuf

#endif
