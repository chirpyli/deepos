/*
 *  linux/kernel/traps.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 'Traps.c' handles hardware traps and faults after we have saved some
 * state in 'asm.s'. Currently mostly a debugging-aid, will be extended
 * to mainly kill the offending process (probably by giving it a signal,
 * but possibly by killing it outright if necessary).
 */
/*
 * 中文说明：asm.s 保存现场后，本文件用 C 函数处理硬件陷阱和故障，打印
 * 出错位置、错误码等调试信息，并让发生异常的进程退出。trap_init() 负责
 * 建立中断描述符表中的陷阱门。
 */
#include <string.h>

#include <linux/head.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/system.h>
#include <asm/segment.h>
#include <asm/io.h>

/*
 * 以下宏用内联汇编读取任意段中的数据，并临时保存/恢复 fs。
 * 组合语句中最后一个表达式的值作为宏的返回值。
 */
/* 从 seg 段的 addr 处读取一个字节。 */
#define get_seg_byte(seg,addr) ({ \
register char __res; \
__asm__("push %%fs;mov %%ax,%%fs;movb %%fs:%2,%%al;pop %%fs" \
	:"=a" (__res):"0" (seg),"m" (*(addr))); \
__res;})

/* 从 seg 段的 addr 处读取一个长字（4 字节）。 */
#define get_seg_long(seg,addr) ({ \
register unsigned long __res; \
__asm__("push %%fs;mov %%ax,%%fs;movl %%fs:%2,%%eax;pop %%fs" \
	:"=a" (__res):"0" (seg),"m" (*(addr))); \
__res;})

/* 读取 fs 段寄存器的当前值。 */
#define _fs() ({ \
register unsigned short __res; \
__asm__("mov %%fs,%%ax":"=a" (__res):); \
__res;})

int do_exit(long code); /* 进程退出处理函数，定义在 exit.c */

void page_exception(void); /* 页异常入口，实际处理在 mm/page.s */

/* 以下函数由 asm.s 或 system_call.s 中的中断入口调用，在 trap_init() 中登记到 IDT。 */
void divide_error(void);
void debug(void);
void nmi(void);
void int3(void);
void overflow(void);
void bounds(void);
void invalid_op(void);
void device_not_available(void);
void double_fault(void);
void coprocessor_segment_overrun(void);
void invalid_TSS(void);
void segment_not_present(void);
void stack_segment(void);
void general_protection(void);
void page_fault(void);
void coprocessor_error(void);
void reserved(void);
void parallel_interrupt(void);
void irq13(void);

/**
 * die - 打印异常现场并终止当前进程
 * @str: 异常名称字符串
 * @esp_ptr: 指向异常时压栈现场的堆栈指针
 * @nr: 异常错误码
 *
 * 打印错误码、CS:EIP、EFLAGS、SS:ESP、fs 和段基址/限长；若异常发生在用户
 * 数据段还打印栈顶内容，最后打印进程号和出错指令前 10 字节，然后调用
 * do_exit() 让当前进程退出。
 */
static void die(char * str,long esp_ptr,long nr)
{
	long * esp = (long *) esp_ptr;
	int i;

	printk("%s: %04x\n\r",str,nr&0xffff);
	/* 打印异常现场：CS:EIP、EFLAGS 和 SS:ESP。 */
	printk("EIP:\t%04x:%p\nEFLAGS:\t%p\nESP:\t%04x:%p\n",
		esp[1],esp[0],esp[2],esp[4],esp[3]);
	printk("fs: %04x\n",_fs());
	printk("base: %p, limit: %p\n",get_base(current->ldt[1]),get_limit(0x17));
	/* 若原堆栈段是用户数据段（0x17），打印用户栈顶的 4 个长字。 */
	if (esp[4] == 0x17) {
		printk("Stack: ");
		for (i=0;i<4;i++)
			printk("%p ",get_seg_long(0x17,i+(long *)esp[3]));
		printk("\n");
	}
	/* 取当前任务号，并打印 pid 和任务数组下标。 */
	str(i);
	printk("Pid: %d, process nr: %d\n\r",current->pid,0xffff & i);
	/* 打印 CS 段中 EIP 处的 10 个字节，便于定位出错指令。 */
	for(i=0;i<10;i++)
		printk("%02x ",0xff & get_seg_byte(esp[1],(i+(char *)esp[0])));
	printk("\n\r");
	do_exit(11);		/* play segment exception */
}

/**
 * do_double_fault - 双重故障异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"double fault"），并终止当前进程。
 */
void do_double_fault(long esp, long error_code)
{
	die("double fault",esp,error_code);
}

/**
 * do_general_protection - 通用保护异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"general protection"），并终止当前进程。
 */
void do_general_protection(long esp, long error_code)
{
	die("general protection",esp,error_code);
}

/**
 * do_divide_error - 除法错误异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"divide error"），并终止当前进程。
 */
void do_divide_error(long esp, long error_code)
{
	die("divide error",esp,error_code);
}

/**
 * do_int3 - 断点异常（int3）处理
 * @esp: 指向中断时压栈现场的指针（EIP/CS/EFLAGS）
 * @error_code: 错误码（int3 不使用）
 * @fs: 中断时的 fs 段寄存器
 * @es: 中断时的 es 段寄存器
 * @ds: 中断时的 ds 段寄存器
 * @ebp: 中断时的 ebp 寄存器
 * @esi: 中断时的 esi 寄存器
 * @edi: 中断时的 edi 寄存器
 * @edx: 中断时的 edx 寄存器
 * @ecx: 中断时的 ecx 寄存器
 * @ebx: 中断时的 ebx 寄存器
 * @eax: 中断时的 eax 寄存器
 *
 * 打印通用寄存器、段寄存器、TR 和返回地址供调试，不终止进程。
 */
void do_int3(long * esp, long error_code,
		long fs,long es,long ds,
		long ebp,long esi,long edi,
		long edx,long ecx,long ebx,long eax)
{
	int tr;

	/* 用 str 指令读取当前任务寄存器中的 TSS 选择子。 */
	__asm__("str %%ax":"=a" (tr):"0" (0));
	printk("eax\t\tebx\t\tecx\t\tedx\n\r%8x\t%8x\t%8x\t%8x\n\r",
		eax,ebx,ecx,edx);
	printk("esi\t\tedi\t\tebp\t\tesp\n\r%8x\t%8x\t%8x\t%8x\n\r",
		esi,edi,ebp,(long) esp);
	printk("\n\rds\tes\tfs\ttr\n\r%4x\t%4x\t%4x\t%4x\n\r",
		ds,es,fs,tr);
	printk("EIP: %8x   CS: %4x  EFLAGS: %8x\n\r",esp[0],esp[1],esp[2]);
}

/**
 * do_nmi - 不可屏蔽中断（NMI）处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"nmi"），并终止当前进程。
 */
void do_nmi(long esp, long error_code)
{
	die("nmi",esp,error_code);
}

/**
 * do_debug - 调试异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"debug"），并终止当前进程。
 */
void do_debug(long esp, long error_code)
{
	die("debug",esp,error_code);
}

/**
 * do_overflow - 溢出异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"overflow"），并终止当前进程。
 */
void do_overflow(long esp, long error_code)
{
	die("overflow",esp,error_code);
}

/**
 * do_bounds - 边界检查异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"bounds"），并终止当前进程。
 */
void do_bounds(long esp, long error_code)
{
	die("bounds",esp,error_code);
}

/**
 * do_invalid_op - 非法指令异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"invalid operand"），并终止当前进程。
 */
void do_invalid_op(long esp, long error_code)
{
	die("invalid operand",esp,error_code);
}

/**
 * do_device_not_available - 设备不可用异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"device not available"），并终止当前进程。
 */
void do_device_not_available(long esp, long error_code)
{
	die("device not available",esp,error_code);
}

/**
 * do_coprocessor_segment_overrun - 协处理器段越界异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"coprocessor segment overrun"），并终止当前进程。
 */
void do_coprocessor_segment_overrun(long esp, long error_code)
{
	die("coprocessor segment overrun",esp,error_code);
}

/**
 * do_invalid_TSS - 非法 TSS 异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"invalid TSS"），并终止当前进程。
 */
void do_invalid_TSS(long esp,long error_code)
{
	die("invalid TSS",esp,error_code);
}

/**
 * do_segment_not_present - 段不存在异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"segment not present"），并终止当前进程。
 */
void do_segment_not_present(long esp,long error_code)
{
	die("segment not present",esp,error_code);
}

/**
 * do_stack_segment - 堆栈段异常处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"stack segment"），并终止当前进程。
 */
void do_stack_segment(long esp,long error_code)
{
	die("stack segment",esp,error_code);
}

/**
 * do_coprocessor_error - 协处理器错误处理
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 错误码
 *
 * 只有最近使用过协处理器的任务才打印调试信息并退出。
 */
void do_coprocessor_error(long esp, long error_code)
{
	if (last_task_used_math != current)
		return;
	die("coprocessor error",esp,error_code);
}

/**
 * do_reserved - 保留异常处理（15、17-47 号）
 * @esp: 指向异常时压栈现场的堆栈指针
 * @error_code: 异常错误码
 *
 * 调用 die() 打印异常现场信息（"reserved (15,17-47) error"），并终止当前进程。
 */
void do_reserved(long esp, long error_code)
{
	die("reserved (15,17-47) error",esp,error_code);
}

/**
 * trap_init - 初始化中断描述符表（IDT）
 *
 * 为 0..16 号异常设置对应陷阱门（3..5 号使用系统门，允许用户态调用）；
 * 17..47 号保留项先指向 reserved，随后单独设定协处理器中断（45 号）和
 * 并行端口中断（39 号），并使能 8259A 的 IRQ2 与 IRQ13。
 */
void trap_init(void)
{
	int i;

	set_trap_gate(0,&divide_error);
	set_trap_gate(1,&debug);
	set_trap_gate(2,&nmi);
	set_system_gate(3,&int3);	/* int3-5 can be called from all */
	set_system_gate(4,&overflow);
	set_system_gate(5,&bounds);
	set_trap_gate(6,&invalid_op);
	set_trap_gate(7,&device_not_available);
	set_trap_gate(8,&double_fault);
	set_trap_gate(9,&coprocessor_segment_overrun);
	set_trap_gate(10,&invalid_TSS);
	set_trap_gate(11,&segment_not_present);
	set_trap_gate(12,&stack_segment);
	set_trap_gate(13,&general_protection);
	set_trap_gate(14,&page_fault);
	set_trap_gate(15,&reserved);
	set_trap_gate(16,&coprocessor_error);
	/* 17..47 号异常暂时都指向 reserved，后续设备初始化时可覆盖。 */
	for (i=17;i<48;i++)
		set_trap_gate(i,&reserved);
	/* 45 号（0x2d）分配给协处理器中断 irq13。 */
	set_trap_gate(45,&irq13);
	/* 允许 8259A 主片的 IRQ2 和从片的 IRQ13。 */
	outb_p(inb_p(0x21)&0xfb,0x21);
	outb(inb_p(0xA1)&0xdf,0xA1);
	/* 39 号（0x27）用于并行端口中断。 */
	set_trap_gate(39,&parallel_interrupt);
}
