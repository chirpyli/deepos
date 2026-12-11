/*
 *  linux/kernel/panic.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * This function is used through-out the kernel (includeinh mm and fs)
 * to indicate a major problem.
 */
/*
 * 中文说明：panic() 用于报告内核中无法恢复的严重错误，打印信息后进入死循环。
 */
#include <linux/kernel.h>	/* 内核通用声明，包括 printk() */
#include <linux/sched.h>	/* 任务数组和 current 等调度相关定义 */

void sys_sync(void);	/* it's really int */ /* 定义在 fs/buffer.c；实际返回 int */

/**
 * panic - 报告无法恢复的内核严重错误并停机
 * @s: 要打印的错误说明字符串
 *
 * 先打印 panic 信息；若不是 0 号任务（交换进程）则调用 sys_sync() 同步文件系统，
 * 最后进入死循环使系统停机。volatile 避免编译器优化掉这个不返回的函数。
 */
volatile void panic(const char * s)
{
	printk("Kernel panic: %s\n\r",s);
	/* 0 号任务是交换进程，此时不做文件系统同步。 */
	if (current == task[0])
		printk("In swapper task - not syncing\n\r");
	else
		sys_sync();	/* 把文件系统缓冲区写回磁盘 */
	for(;;);		/* 不再返回，系统停在这里 */
}
