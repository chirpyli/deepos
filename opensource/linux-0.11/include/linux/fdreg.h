/*
 * This file contains some defines for the floppy disk controller.
 * Various sources. Mostly "IBM Microcomputers: A Programmers
 * Handbook", Sanches and Canton.
 *
 * 软盘头文件：含有软盘控制器参数的一些定义，资料主要来源于
 * Sanches 和 Canton 的《IBM 微型计算机程序员手册》。
 */
#ifndef _FDREG_H
#define _FDREG_H

extern int ticks_to_floppy_on(unsigned int nr); // 返回软驱 nr 启动电机所需等待的时钟滴答数
extern void floppy_on(unsigned int nr); // 启动软驱 nr 的电机
extern void floppy_off(unsigned int nr); // 关闭软驱 nr 的电机
extern void floppy_select(unsigned int nr); // 选中软驱 nr
extern void floppy_deselect(unsigned int nr); // 撤销选中软驱 nr

/* 软盘控制器寄存器端口（S&C 手册约 340 页） */
#define FD_STATUS	0x3f4  // 软盘控制器主状态寄存器端口
#define FD_DATA		0x3f5  // 软盘控制器数据寄存器端口
#define FD_DOR		0x3f2  /* Digital Output Register */  // 数字输出寄存器端口
#define FD_DIR		0x3f7  /* Digital Input Register (read) */  // 数字输入寄存器端口（只读）
#define FD_DCR		0x3f7  /* Diskette Control Register (write)*/  // 软盘控制寄存器端口（只写）

/* Bits of main status register */
/* 主状态寄存器各位含义 */
#define STATUS_BUSYMASK	0x0F  /* drive busy mask */  // 驱动器忙屏蔽码
#define STATUS_BUSY	0x10  /* FDC busy */  // FDC 忙
#define STATUS_DMA	0x20  /* 0- DMA mode */  // 0 表示处于 DMA 模式
#define STATUS_DIR	0x40  /* 0- cpu->fdc */  // 0 表示 CPU 到 FDC 方向
#define STATUS_READY	0x80  /* Data reg ready */  // 数据寄存器就绪

/* Bits of FD_ST0 */
/* 状态寄存器 ST0 各位含义 */
#define ST0_DS		0x03  /* drive select mask */  // 驱动器选择屏蔽码
#define ST0_HA		0x04  /* Head (Address) */  // 磁头（地址）位
#define ST0_NR		0x08  /* Not Ready */  // 未就绪
#define ST0_ECE		0x10  /* Equipment chech error */  // 设备故障检查错
#define ST0_SE		0x20  /* Seek end */  // 寻道结束
#define ST0_INTR	0xC0  /* Interrupt code mask */  // 中断码屏蔽码

/* Bits of FD_ST1 */
/* 状态寄存器 ST1 各位含义 */
#define ST1_MAM		0x01  /* Missing Address Mark */  // 缺少地址标记
#define ST1_WP		0x02  /* Write Protect */  // 写保护
#define ST1_ND		0x04  /* No Data - unreadable */  // 无数据（不可读）
#define ST1_OR		0x10  /* OverRun */  // 数据超时（OverRun）
#define ST1_CRC		0x20  /* CRC error in data or addr */  // 数据或地址区 CRC 校验错
#define ST1_EOC		0x80  /* End Of Cylinder */  // 磁道结束

/* Bits of FD_ST2 */
/* 状态寄存器 ST2 各位含义 */
#define ST2_MAM		0x01  /* Missing Addess Mark (again) */  // 缺少地址标记（再次）
#define ST2_BC		0x02  /* Bad Cylinder */  // 坏磁道
#define ST2_SNS		0x04  /* Scan Not Satisfied */  // 扫描条件不满足
#define ST2_SEH		0x08  /* Scan Equal Hit */  // 扫描相等命中
#define ST2_WC		0x10  /* Wrong Cylinder */  // 磁道错误
#define ST2_CRC		0x20  /* CRC error in data field */  // 数据字段 CRC 错
#define ST2_CM		0x40  /* Control Mark = deleted */  // 控制标记＝已删除

/* Bits of FD_ST3 */
/* 状态寄存器 ST3 各位含义 */
#define ST3_HA		0x04  /* Head (Address) */  // 磁头（地址）位
#define ST3_TZ		0x10  /* Track Zero signal (1=track 0) */  // 零磁道信号（1 表示在 0 道）
#define ST3_WP		0x40  /* Write Protect */  // 写保护

/* Values for FD_COMMAND */
/* 软盘控制器命令字取值 */
#define FD_RECALIBRATE	0x07  /* move to track 0 */  // 重新校准（移动到 0 磁道）
#define FD_SEEK		0x0F  /* seek track */  // 寻道
#define FD_READ		0xE6  /* read with MT, MFM, SKip deleted */  // 读数据（MT、MFM、跳过删除标记）
#define FD_WRITE	0xC5  /* write with MT, MFM */  // 写数据（MT、MFM）
#define FD_SENSEI	0x08  /* Sense Interrupt Status */  // 读取中断状态
#define FD_SPECIFY	0x03  /* specify HUT etc */  // 设置驱动器参数（HUT 等）

/* DMA commands */
/* DMA 控制器命令 */
#define DMA_READ	0x46  // DMA 读命令
#define DMA_WRITE	0x4A  // DMA 写命令

#endif
