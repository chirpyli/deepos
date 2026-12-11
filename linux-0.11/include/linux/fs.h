/*
 * This file has definitions for some important file table
 * structures etc.
 */
/*
 * 本文件定义了一些重要的文件表结构等。
 */

#ifndef _FS_H
#define _FS_H

#include <sys/types.h>	/* 类型头文件：定义了基本的系统数据类型。 */

/* devices are as follows: (same as minix, so we can use the minix
 * file system. These are major numbers.)
 *
 * 0 - unused (nodev)
 * 1 - /dev/mem
 * 2 - /dev/fd
 * 3 - /dev/hd
 * 4 - /dev/ttyx
 * 5 - /dev/tty
 * 6 - /dev/lp
 * 7 - unnamed pipes
 */
/*
 * 系统所支持的设备如下（与 MINIX 系统一致，因此可以使用 MINIX 的文件系统）。
 * 以下这些是主设备号：
 *
 * 0 - 没有用到（nodev）。
 * 1 - /dev/mem，内存设备。
 * 2 - /dev/fd，软盘设备。
 * 3 - /dev/hd，硬盘设备。
 * 4 - /dev/ttyx，tty 串行终端设备。
 * 5 - /dev/tty，tty 控制台设备。
 * 6 - /dev/lp，打印机设备。
 * 7 - unnamed pipes，没有名字的管道。
 */

#define IS_SEEKABLE(x) ((x)>=1 && (x)<=3)	/* 判断设备是否可以寻址定位。 */

#define READ 0	/* 读。 */
#define WRITE 1	/* 写。 */
#define READA 2		/* read-ahead - don't pause */ /* 预读：不等待。 */
#define WRITEA 3	/* "write-ahead" - silly, but somewhat useful */ /* 写前预写：有些用途。 */

void buffer_init(long buffer_end);	/* 初始化缓冲区，buffer_end 指定缓冲区结束地址。 */

#define MAJOR(a) (((unsigned)(a))>>8)	/* 取高字节（主设备号）。 */
#define MINOR(a) ((a)&0xff)	/* 取低字节（次设备号）。 */

#define NAME_LEN 14	/* 文件名长度值。 */
#define ROOT_INO 1	/* 根 i 节点号。 */

#define I_MAP_SLOTS 8	/* i 节点位图块数。 */
#define Z_MAP_SLOTS 8	/* 区块（数据块）位图块数。 */
#define SUPER_MAGIC 0x137F	/* 文件系统魔数。 */

#define NR_OPEN 20	/* 可同时打开的文件数。 */
#define NR_INODE 32	/* 系统同时最多使用的 i 节点项数。 */
#define NR_FILE 64	/* 系统最多文件项数（文件表项数）。 */
#define NR_SUPER 8	/* 系统所有超级块项数（超级块表项数）。 */
#define NR_HASH 307	/* 缓冲区 Hash 表项数。 */
#define NR_BUFFERS nr_buffers	/* 系统所有缓冲区项数；初始值后不再改变。 */
#define BLOCK_SIZE 1024	/* 数据块长度（字节数）。 */
#define BLOCK_SIZE_BITS 10	/* 数据块长度所占位移位数。 */
#ifndef NULL
#define NULL ((void *) 0)
#endif

#define INODES_PER_BLOCK ((BLOCK_SIZE)/(sizeof (struct d_inode)))	/* 每个区块可存储的 i 节点数。 */
#define DIR_ENTRIES_PER_BLOCK ((BLOCK_SIZE)/(sizeof (struct dir_entry)))	/* 每个区块可存储的目录项数。 */

/* 管道头、管道尾、管道大小、管道空、管道满、管道头指针增 1。 */
#define PIPE_HEAD(inode) ((inode).i_zone[0])	/* 管道头。 */
#define PIPE_TAIL(inode) ((inode).i_zone[1])	/* 管道尾。 */
#define PIPE_SIZE(inode) ((PIPE_HEAD(inode)-PIPE_TAIL(inode))&(PAGE_SIZE-1))	/* 管道大小。 */
#define PIPE_EMPTY(inode) (PIPE_HEAD(inode)==PIPE_TAIL(inode))	/* 管道空。 */
#define PIPE_FULL(inode) (PIPE_SIZE(inode)==(PAGE_SIZE-1))	/* 管道满。 */
#define INC_PIPE(head) \
__asm__("incl %0\n\tandl $4095,%0"::"m" (head)) /* 管道头指针增 1，并对页大小取模。 */

typedef char buffer_block[BLOCK_SIZE];	/* 数据块缓冲区。 */

/*
 * 缓冲区头数据结构（很重要）。
 * 程序中常用 bh 表示该类型的变量。
 */
struct buffer_head {
	char * b_data;			/* pointer to data block (1024 bytes) */ /* 指向数据块的指针。 */
	unsigned long b_blocknr;	/* block number */ /* 块号。 */
	unsigned short b_dev;		/* device (0 = free) */ /* 数据块所在设备号。 */
	unsigned char b_uptodate;	/* 更新标志：表示数据是否已更新。 */
	unsigned char b_dirt;		/* 0-clean,1-dirty */ /* 修改标志：0 未修改，1 已修改。 */
	unsigned char b_count;		/* users using this block */ /* 使用该块的用户数。 */
	unsigned char b_lock;		/* 0 - ok, 1 -locked */ /* 缓冲区是否被锁定。 */
	struct task_struct * b_wait;	/* 等待该缓冲区解锁的任务。 */
	struct buffer_head * b_prev;	/* hash 链表中的前一块（用于缓冲区管理）。 */
	struct buffer_head * b_next;	/* hash 链表中的后一块。 */
	struct buffer_head * b_prev_free;	/* 空闲链表中的前一块。 */
	struct buffer_head * b_next_free;	/* 空闲链表中的后一块。 */
};

/* 磁盘上的 i 节点数据结构。 */
struct d_inode {
	unsigned short i_mode;	/* 文件类型和属性（rwx 位）。 */
	unsigned short i_uid;	/* 用户 ID（文件属主标识符）。 */
	unsigned long i_size;	/* 文件大小（字节数）。 */
	unsigned long i_time;	/* 修改时间（自 1970-1-1 0 时起，秒）。 */
	unsigned char i_gid;	/* 组 ID（文件属主所在组）。 */
	unsigned char i_nlinks;	/* 链接数（多个目录项指向该 i 节点）。 */
	unsigned short i_zone[9];	/* 直接 0-6、间接 7 或双重间接 8 的区块号；zone 即磁盘块。 */
};

/* 内存中的 i 节点结构：前 7 项与 d_inode 完全一致。 */
struct m_inode {
	unsigned short i_mode;	/* 文件类型和属性（rwx 位）。 */
	unsigned short i_uid;	/* 用户 ID（文件属主标识符）。 */
	unsigned long i_size;	/* 文件大小（字节数）。 */
	unsigned long i_mtime;	/* 修改时间（自 1970-1-1 0 时起，秒）。 */
	unsigned char i_gid;	/* 组 ID（文件属主所在组）。 */
	unsigned char i_nlinks;	/* 文件目录项链接数。 */
	unsigned short i_zone[9];	/* 直接 0-6、间接 7 或双重间接 8 的区块号。 */
/* these are in memory also */
/* 以下字段仅在内存中维护。 */
	struct task_struct * i_wait;	/* 等待该 i 节点的进程。 */
	unsigned long i_atime;	/* 最后访问时间。 */
	unsigned long i_ctime;	/* i 节点自身修改时间。 */
	unsigned short i_dev;	/* i 节点所在设备号。 */
	unsigned short i_num;	/* i 节点号。 */
	unsigned short i_count;	/* i 节点被使用次数，0 表示空闲。 */
	unsigned char i_lock;	/* 锁定标志。 */
	unsigned char i_dirt;	/* 已修改标志。 */
	unsigned char i_pipe;	/* 管道标志。 */
	unsigned char i_mount;	/* 安装标志。 */
	unsigned char i_seek;	/* 搜索标志（lseek 时使用）。 */
	unsigned char i_update;	/* 更新标志。 */
};

/* 文件结构：用于建立文件表与 i 节点之间的联系。 */
struct file {
	unsigned short f_mode;	/* 文件操作模式（RW 位）。 */
	unsigned short f_flags;	/* 文件打开和控制标志。 */
	unsigned short f_count;	/* 对该文件的引用计数。 */
	struct m_inode * f_inode;	/* 指向对应的 i 节点。 */
	off_t f_pos;	/* 文件位置（读写偏移量）。 */
};

/* 内存中的超级块结构。 */
struct super_block {
	unsigned short s_ninodes;	/* i 节点数。 */
	unsigned short s_nzones;	/* 区块数。 */
	unsigned short s_imap_blocks;	/* i 节点位图所占数据块数。 */
	unsigned short s_zmap_blocks;	/* 区块位图所占数据块数。 */
	unsigned short s_firstdatazone;	/* 第一个数据区块号。 */
	unsigned short s_log_zone_size;	/* log 数据块数/区块（以 2 为底）。 */
	unsigned long s_max_size;	/* 文件最大长度。 */
	unsigned short s_magic;	/* 文件系统魔数。 */
/* These are only in memory */
/* 以下字段仅在内存中维护。 */
	struct buffer_head * s_imap[8];	/* i 节点位图缓冲区指针数组（占用 8 块，可表示 64M）。 */
	struct buffer_head * s_zmap[8];	/* 区块位图缓冲区指针数组（占用 8 块）。 */
	unsigned short s_dev;	/* 超级块所在设备号。 */
	struct m_inode * s_isup;	/* 被安装文件系统根目录的 i 节点（isup - super i）。 */
	struct m_inode * s_imount;	/* 被安装到的 i 节点。 */
	unsigned long s_time;	/* 修改时间。 */
	struct task_struct * s_wait;	/* 等待该超级块的进程。 */
	unsigned char s_lock;	/* 被锁定标志。 */
	unsigned char s_rd_only;	/* 只读标志。 */
	unsigned char s_dirt;	/* 已修改标志。 */
};

/* 磁盘上的超级块结构：与上面内存结构的前 8 项完全一致。 */
struct d_super_block {
	unsigned short s_ninodes;	/* i 节点数。 */
	unsigned short s_nzones;	/* 区块数。 */
	unsigned short s_imap_blocks;	/* i 节点位图所占数据块数。 */
	unsigned short s_zmap_blocks;	/* 区块位图所占数据块数。 */
	unsigned short s_firstdatazone;	/* 第一个数据区块号。 */
	unsigned short s_log_zone_size;	/* log 数据块数/区块（以 2 为底）。 */
	unsigned long s_max_size;	/* 文件最大长度。 */
	unsigned short s_magic;	/* 文件系统魔数。 */
};

/* 文件目录项结构。 */
struct dir_entry {
	unsigned short inode;	/* i 节点号。 */
	char name[NAME_LEN];	/* 文件名，长度 NAME_LEN=14。 */
};

extern struct m_inode inode_table[NR_INODE];	/* i 节点表数组（32 项）。 */
extern struct file file_table[NR_FILE];	/* 文件表数组（64 项）。 */
extern struct super_block super_block[NR_SUPER];	/* 超级块数组（8 项）。 */
extern struct buffer_head * start_buffer;	/* 缓冲区起始内存位置。 */
extern int nr_buffers;	/* 缓冲区项数。 */

/* 软盘操作函数原型。 */
/* 检查驱动器中软盘是否改变。 */
extern void check_disk_change(int dev);
/* 检查指定软驱中软盘更换情况：更换了返回 1，否则返回 0。 */
extern int floppy_change(unsigned int nr);
/* 设置启动指定驱动器所需等待时间（设置等待定时器）。 */
extern int ticks_to_floppy_on(unsigned int dev);
/* 启动指定软盘驱动器。 */
extern void floppy_on(unsigned int dev);
/* 关闭指定的软盘驱动器。 */
extern void floppy_off(unsigned int dev);

/* 以下是文件系统操作管理用的函数原型。 */
/* 将 i 节点指定的文件截为 0。 */
extern void truncate(struct m_inode * inode);
/* 刷新 i 节点信息。 */
extern void sync_inodes(void);
/* 等待指定的 i 节点。 */
extern void wait_on(struct m_inode * inode);
/* 取数据块 block 在设备上对应的逻辑块号。 */
extern int bmap(struct m_inode * inode,int block);
/* 在 i 节点的数据区中创建数据块，并返回设备上对应的逻辑块号。 */
extern int create_block(struct m_inode * inode,int block);
/* 取指定路径名的 i 节点号。 */
extern struct m_inode * namei(const char * pathname);
/* 根据路径名为打开文件操作作准备。 */
extern int open_namei(const char * pathname, int flag, int mode,
	struct m_inode ** res_inode);
/* 释放一个 i 节点（回写到设备）。 */
extern void iput(struct m_inode * inode);
/* 从设备上取指定 i 节点号的一个 i 节点。 */
extern struct m_inode * iget(int dev,int nr);
/* 取得（申请一个）空闲 i 节点；返回为 i 节点指针（失败时为 NULL）。 */
extern struct m_inode * get_empty_inode(void);
/* 取得（申请一个）管道 i 节点。 */
extern struct m_inode * get_pipe_inode(void);
/* 在哈希表中查找指定数据块；返回找到的缓冲区头指针。 */
extern struct buffer_head * get_hash_table(int dev, int block);
/* 取/写数据块（必要时先从设备读入）。 */
extern struct buffer_head * getblk(int dev, int block);
/* 读写指定缓冲区。 */
extern void ll_rw_block(int rw, struct buffer_head * bh);
/* 释放指定数据块。 */
extern void brelse(struct buffer_head * buf);
/* 读取指定设备上的指定块，返回缓冲区头指针。 */
extern struct buffer_head * bread(int dev,int block);
/* 将 4 个数据块读到指定地址的内存中（一页）。 */
extern void bread_page(unsigned long addr,int dev,int b[4]);
/* 从设备预读一个数据块，并可继续预读后续块。 */
extern struct buffer_head * breada(int dev,int block,...);
/* 在设备上分配一个新块，返回块号并置位对应位图。 */
extern int new_block(int dev);
/* 释放设备上的一个块。 */
extern void free_block(int dev, int block);
/* 在设备上分配一个新 i 节点，返回 i 节点指针。 */
extern struct m_inode * new_inode(int dev);
/* 释放一个 i 节点。 */
extern void free_inode(struct m_inode * inode);
/* 刷新指定设备的缓冲区。 */
extern int sync_dev(int dev);
/* 取指定设备的超级块。 */
extern struct super_block * get_super(int dev);
extern int ROOT_DEV;	/* 根设备号。 */

/* 安装根文件系统。 */
extern void mount_root(void);

#endif
