#ifndef _HEAD_H
#define _HEAD_H

/*
 * head.h 定义 Intel CPU 中描述符的简单结构，以及各描述符项的编号。
 * 这些定义由 head.s、traps.c、sched.c 等共用，是保护模式段机制的公共契约。
 */

/* 段描述符结构：每个描述符由两个 32 位字段组成，共 8 字节 */
typedef struct desc_struct {
	unsigned long a,b;
} desc_table[256];			/* 描述符表类型：每张表最多 256 项 */

/* 页目录数组：1024 项，每项 4 字节，页目录位于物理地址 0（见 head.s） */
extern unsigned long pg_dir[1024];
/* 中断描述符表 IDT 和全局描述符表 GDT；两者类型相同，都是 desc_table */
extern desc_table idt,gdt;

/* GDT 中固定的前 4 项：第 0 项不用，第 3 项是 Linux 未使用的系统段描述符 */
#define GDT_NUL 0			/* 全局描述符表第 0 项，空描述符，不使用 */
#define GDT_CODE 1			/* 第 1 项，内核代码段描述符 */
#define GDT_DATA 2			/* 第 2 项，内核数据段描述符 */
#define GDT_TMP 3			/* 第 3 项，系统段描述符，Linux 没有使用 */

/* LDT 中固定的前 3 项：每个任务的用户态代码段和数据段描述符 */
#define LDT_NUL 0			/* 局部描述符表第 0 项，空描述符，不使用 */
#define LDT_CODE 1			/* 第 1 项，用户程序代码段描述符 */
#define LDT_DATA 2			/* 第 2 项，用户程序数据段描述符 */

#endif
