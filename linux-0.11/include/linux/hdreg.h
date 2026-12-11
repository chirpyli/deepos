/*
 * This file contains some defines for the AT-hd-controller.
 * Various sources. Check out some definitions (see comments with
 * a ques).
 *
 * 硬盘参数头文件：定义 AT 硬盘控制器的编程寄存器端口、状态码以及分区表结构等信息。
 * 部分定义（带问号处）尚需进一步核实。
 */
#ifndef _HDREG_H
#define _HDREG_H

/* 硬盘控制器寄存器端口。参考：IBM AT BIOS 程序清单 */
#define HD_DATA		0x1f0  /* _CTL when writing */  // 数据寄存器（写时为控制寄存器）
#define HD_ERROR	0x1f1  /* see err-bits */  // 错误寄存器（读）/预补偿寄存器（写）
#define HD_NSECTOR	0x1f2  /* nr of sectors to read/write */  // 要读/写的扇区数
#define HD_SECTOR	0x1f3  /* starting sector */  // 起始扇区号
#define HD_LCYL		0x1f4  /* starting cylinder */  // 起始柱面号低字节
#define HD_HCYL		0x1f5  /* high byte of starting cyl */  // 起始柱面号高字节
#define HD_CURRENT	0x1f6  /* 101dhhhh , d=drive, hhhh=head */  // 当前驱动器/磁头寄存器（101dhhhh，d=驱动器，hhhh=磁头）
#define HD_STATUS	0x1f7  /* see status-bits */  // 状态寄存器（读）/命令寄存器（写）
#define HD_PRECOMP HD_ERROR  /* same io address, read=error, write=precomp */  // 预补偿寄存器，与错误寄存器同一端口（读为错误，写为预补偿）
#define HD_COMMAND HD_STATUS  /* same io address, read=status, write=cmd */  // 命令寄存器，与状态寄存器同一端口（读为状态，写为命令）

#define HD_CMD		0x3f6  // 硬盘控制器控制寄存器

/* Bits of HD_STATUS */
/* 硬盘状态寄存器各位含义 */
#define ERR_STAT	0x01  // 有错误
#define INDEX_STAT	0x02  // 索引信号
#define ECC_STAT	0x04  /* Corrected error */  // ECC 已纠正错误
#define DRQ_STAT	0x08  // 数据请求
#define SEEK_STAT	0x10  // 寻道完成
#define WRERR_STAT	0x20  // 写错误
#define READY_STAT	0x40  // 驱动器就绪
#define BUSY_STAT	0x80  // 控制器忙

/* Values for HD_COMMAND */
/* 硬盘命令字取值 */
#define WIN_RESTORE		0x10  // 恢复（回到 0 道）
#define WIN_READ		0x20  // 读扇区
#define WIN_WRITE		0x30  // 写扇区
#define WIN_VERIFY		0x40  // 校验扇区
#define WIN_FORMAT		0x50  // 格式化磁道
#define WIN_INIT		0x60  // 驱动器初始化
#define WIN_SEEK 		0x70  // 寻道
#define WIN_DIAGNOSE		0x90  // 驱动器诊断
#define WIN_SPECIFY		0x91  // 设置驱动器参数

/* Bits for HD_ERROR */
/* 硬盘错误寄存器各位含义 */
#define MARK_ERR	0x01  /* Bad address mark ? */  // 地址标记错误
#define TRK0_ERR	0x02  /* couldn't find track 0 */  // 找不到 0 磁道
#define ABRT_ERR	0x04  /* ? */  // 命令中止
#define ID_ERR		0x10  /* ? */  // ID 字段错误
#define ECC_ERR		0x40  /* ? */  // ECC 校验错误
#define	BBD_ERR		0x80  /* ? */  // 坏块表错误

/* 硬盘分区表项结构（位于引导扇区分区表 0x1BE 处，共 4 项） */
struct partition {
	unsigned char boot_ind;		/* 0x80 - active (unused) */ // 0x80 表示活动分区（本内核未使用）
	unsigned char head;		/* ? */ // 分区起始磁头号
	unsigned char sector;		/* ? */ // 分区起始扇区号
	unsigned char cyl;		/* ? */ // 分区起始柱面号
	unsigned char sys_ind;		/* ? */ // 分区系统类型标识
	unsigned char end_head;		/* ? */ // 分区结束磁头号
	unsigned char end_sector;	/* ? */ // 分区结束扇区号
	unsigned char end_cyl;		/* ? */ // 分区结束柱面号
	unsigned int start_sect;	/* starting sector counting from 0 */ // 分区起始扇区号（从 0 计）
	unsigned int nr_sects;		/* nr of sectors in partition */ // 分区所占扇区数
};

#endif
