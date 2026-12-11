/*
 *  linux/fs/file_table.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件表：
 * 该程序目前是空的，仅定义了一个文件表数组。整个系统中所有进程打开的文件
 * 都通过这个全局文件表 file_table[] 来管理，表项结构为 struct file，包含
 * 文件引用计数、i 节点指针、读写位置和打开模式等信息。
 */

#include <linux/fs.h>		/* 文件系统头文件：定义文件表结构（file、buffer_head、m_inode 等） */

struct file file_table[NR_FILE];	/* 文件表数组（NR_FILE 个表项） */
