/*
 * linux/kernel/math/math_emulate.c
 *
 * (C) 1991 Linus Torvalds
 */

/*
 * This directory should contain the math-emulation code.
 * Currently only results in a signal.
 */
/*
 * 中文说明：math 目录用于存放数学协处理器仿真代码。当前版本尚未实现仿真，
 * 只在协处理器指令触发异常时向进程发送 SIGFPE 信号。
 */

#include <signal.h>

#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/segment.h>

/**
 * math_emulate - 协处理器指令陷入的 C 处理函数
 * @edi: 陷入时压栈的 edi 寄存器值
 * @esi: 陷入时压栈的 esi 寄存器值
 * @ebp: 陷入时压栈的 ebp 寄存器值
 * @sys_call_ret: 系统调用返回地址（占位参数）
 * @eax: 陷入时压栈的 eax 寄存器值
 * @ebx: 陷入时压栈的 ebx 寄存器值
 * @ecx: 陷入时压栈的 ecx 寄存器值
 * @edx: 陷入时压栈的 edx 寄存器值
 * @fs: 陷入时压栈的 fs 段寄存器值
 * @es: 陷入时压栈的 es 段寄存器值
 * @ds: 陷入时压栈的 ds 段寄存器值
 * @eip: 触发异常的指令地址
 * @cs: 触发异常时的代码段选择子
 * @eflags: 陷入时压栈的标志寄存器值
 * @ss: 陷入时压栈的栈段选择子
 * @esp: 陷入时压栈的栈指针
 *
 * 由 system_call.s 中的 int7 入口调用。当前版本尚未实现仿真，只打印指令信息
 * 并向当前进程发出 SIGFPE 信号；内核态执行协处理器指令将触发 panic。
 */
void math_emulate(long edi, long esi, long ebp, long sys_call_ret,
	long eax,long ebx,long ecx,long edx,
	unsigned short fs,unsigned short es,unsigned short ds,
	unsigned long eip,unsigned short cs,unsigned long eflags,
	unsigned short ss, unsigned long esp)
{
	unsigned char first, second;

/* 0x0007 means user code space */
/* 代码中的 0x000F 是用户代码段选择子；内核态执行协处理器指令将无法仿真。 */
	if (cs != 0x000F) {
		printk("math_emulate: %04x:%08x\n\r",cs,eip);
		panic("Math emulation needed in kernel");
	}
	/* 从用户代码段读取触发异常的指令前两个字节，仅用于打印。 */
	first = get_fs_byte((char *)((*&eip)++));
	second = get_fs_byte((char *)((*&eip)++));
	printk("%04x:%08x %02x %02x\n\r",cs,eip-2,first,second);
	current->signal |= 1<<(SIGFPE-1);	/* 向当前进程发出浮点异常信号 */
}

/**
 * math_error - 协处理器错误处理
 *
 * 用 fnclex 指令清除协处理器的异常和状态标志，并通知上次使用该协处理器的
 * 进程（向其发出 SIGFPE 信号）。
 */
void math_error(void)
{
	__asm__("fnclex");	/* 清除协处理器的异常和状态标志 */
	if (last_task_used_math)
		last_task_used_math->signal |= 1<<(SIGFPE-1);
}
