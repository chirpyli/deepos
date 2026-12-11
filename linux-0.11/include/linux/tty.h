/*
 * tty 头文件：定义 tty_io.c 使用的一些结构和常量。
 *
 * 注意！修改本文件前请确认不会破坏 rs_io.s 或 con_io.s。有些常量在系统中是硬编码的
 * （主要是 tty_queue 结构中各字段的偏移量）。
 *
 * 上面英文注释大意为：tty.h 定义 tty_io.c 使用的一些结构和定义；注意不要随意改动，
 * 除非确认 rs_io.s 或 con_io.s 不会出问题，某些常量已被硬编码进系统。
 */

#ifndef _TTY_H
#define _TTY_H

#include <termios.h>

#define TTY_BUF_SIZE 1024 // tty 中字符缓冲队列的大小

/* tty 字符缓冲队列结构：用 head/tail 作为环形缓冲区的读写指针 */
struct tty_queue {
	unsigned long data;               // 队列相关数据（串口/控制台使用）
	unsigned long head;               // 环形缓冲区写指针（队尾）
	unsigned long tail;               // 环形缓冲区读指针（队头）
	struct task_struct * proc_list;   // 等待该队列的进程链表
	char buf[TTY_BUF_SIZE];           // 环形缓冲区本身
};

#define INC(a) ((a) = ((a)+1) & (TTY_BUF_SIZE-1)) // 环形指针加 1
#define DEC(a) ((a) = ((a)-1) & (TTY_BUF_SIZE-1)) // 环形指针减 1
#define EMPTY(a) ((a).head == (a).tail) // 队列为空
#define LEFT(a) (((a).tail-(a).head-1)&(TTY_BUF_SIZE-1)) // 队列剩余空间
#define LAST(a) ((a).buf[(TTY_BUF_SIZE-1)&((a).head-1)]) // 队列中最后一个字符
#define FULL(a) (!LEFT(a)) // 队列已满
#define CHARS(a) (((a).head-(a).tail)&(TTY_BUF_SIZE-1)) // 队列中的字符数
#define GETCH(queue,c) \
(void)({c=(queue).buf[(queue).tail];INC((queue).tail);})
#define PUTCH(c,queue) \
(void)({(queue).buf[(queue).head]=(c);INC((queue).head);})

#define INTR_CHAR(tty) ((tty)->termios.c_cc[VINTR]) // 取中断字符（^C）
#define QUIT_CHAR(tty) ((tty)->termios.c_cc[VQUIT]) // 取退出字符
#define ERASE_CHAR(tty) ((tty)->termios.c_cc[VERASE]) // 取擦除字符
#define KILL_CHAR(tty) ((tty)->termios.c_cc[VKILL]) // 取删除行字符
#define EOF_CHAR(tty) ((tty)->termios.c_cc[VEOF]) // 取文件结束字符
#define START_CHAR(tty) ((tty)->termios.c_cc[VSTART]) // 取启动输出字符（^Q）
#define STOP_CHAR(tty) ((tty)->termios.c_cc[VSTOP]) // 取停止输出字符（^S）
#define SUSPEND_CHAR(tty) ((tty)->termios.c_cc[VSUSP]) // 取挂起字符（^Z）

/* tty 设备结构：每种 tty 设备一个实例，tty_table[] 为其数组 */
struct tty_struct {
	struct termios termios; // 该 tty 的 termios 属性（线路规程设置）
	int pgrp;               // 该 tty 所属的前台进程组号
	int stopped;            // 该 tty 是否被停止（流控）
	void (*write)(struct tty_struct * tty); // 底层写函数指针
	struct tty_queue read_q;      // 原始输入字符队列
	struct tty_queue write_q;     // 待输出字符队列
	struct tty_queue secondary;   // 经过线路规程加工后的规范输入队列
	};

extern struct tty_struct tty_table[]; // tty 结构数组（串口、控制台等）

/*	intr=^C		quit=^|		erase=del	kill=^U
	eof=^D		vtime=\0	vmin=\1		sxtc=\0
	start=^Q	stop=^S		susp=^Z		eol=\0
	reprint=^R	discard=^U	werase=^W	lnext=^V
	eol2=\0
*/
#define INIT_C_CC "\003\034\177\025\004\0\1\0\021\023\032\0\022\017\027\026\0" // 控制字符数组 c_cc[] 的默认值，对应上方注释

void rs_init(void); // 初始化串行终端
void con_init(void); // 初始化控制台终端
void tty_init(void); // 初始化 tty 子系统

int tty_read(unsigned c, char * buf, int n); // 从 tty c 读 n 个字符到 buf
int tty_write(unsigned c, char * buf, int n); // 向 tty c 写 buf 中的 n 个字符

void rs_write(struct tty_struct * tty); // 向串行终端写数据
void con_write(struct tty_struct * tty); // 向控制台写数据

void copy_to_cooked(struct tty_struct * tty); // 把原始输入队列 read_q 中的数据经过线路规程加工后放入 secondary 队列

#endif
