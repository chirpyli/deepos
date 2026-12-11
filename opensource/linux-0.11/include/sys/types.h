#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H

#ifndef _SIZE_T
#define _SIZE_T
typedef unsigned int size_t;
#endif

#ifndef _TIME_T
#define _TIME_T
typedef long time_t;
#endif

#ifndef _PTRDIFF_T
#define _PTRDIFF_T
typedef long ptrdiff_t;
#endif

#ifndef NULL
#define NULL ((void *) 0)
#endif

typedef int pid_t;         // 进程标识符类型
typedef unsigned short uid_t;    // 用户标识符类型
typedef unsigned char gid_t;     // 组标识符类型
typedef unsigned short dev_t;    // 设备号类型
typedef unsigned short ino_t;    // i 节点号类型
typedef unsigned short mode_t;   // 文件模式类型
typedef unsigned short umode_t;  // 用户文件模式类型
typedef unsigned char nlink_t;   // 文件硬连接数类型
typedef int daddr_t;       // 磁盘块地址类型
typedef long off_t;        // 文件偏移量/长度类型
typedef unsigned char u_char;
typedef unsigned short ushort;

typedef struct { int quot,rem; } div_t;   // 整数除法结果（商和余数）
typedef struct { long quot,rem; } ldiv_t; // 长整数除法结果

/* 文件系统统计结构 */
struct ustat {
	daddr_t f_tfree;
	ino_t f_tinode;
	char f_fname[6];
	char f_fpack[6];
};

#endif
