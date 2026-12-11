/*
 *  linux/kernel/system_call.s
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *  system_call.s  contains the system-call low-level handling routines.
 * This also contains the timer-interrupt handler, as some of the code is
 * the same. The hd- and flopppy-interrupts are also here.
 *
 * NOTE: This code handles signal-recognition, which happens every time
 * after a timer-interrupt and after each system call. Ordinary interrupts
 * don't handle signal-recognition, as that would clutter them up totally
 * unnecessarily.
 *
 * Stack layout in 'ret_from_system_call':
 *
 *	 0(%esp) - %eax
 *	 4(%esp) - %ebx
 *	 8(%esp) - %ecx
 *	 C(%esp) - %edx
 *	10(%esp) - %fs
 *	14(%esp) - %es
 *	18(%esp) - %ds
 *	1C(%esp) - %eip
 *	20(%esp) - %cs
 *	24(%esp) - %eflags
 *	28(%esp) - %oldesp
 *	2C(%esp) - %oldss
 */

/*
 * 中文说明：本文件实现 int 0x80 系统调用入口，以及部分中断/异常入口。
 * 这些入口通常先把寄存器按统一顺序压栈，把 ds/es 切换到内核数据段
 * （0x10），并让 fs 指向用户数据段（0x17），然后调用相应的 C 函数。
 *
 * 系统调用、定时器中断和协处理器相关异常返回时，会进入公共路径
 * ret_from_sys_call：先检查是否需要重新调度，再检查是否有未阻塞的
 * 用户态信号需要处理；最后恢复寄存器并通过 iret 返回原程序。
 *
 * 文件开头给出的寄存器偏移对应 ret_from_sys_call 处的栈帧；下面的
 * state/counter/signal 等宏是 task_struct 中的字段偏移。
 */

# 子进程退出或终止时发送给父进程的信号编号。
SIG_CHLD	= 17

# 栈帧中各寄存器的偏移，与文件开头给出的栈布局一致。
EAX		= 0x00
EBX		= 0x04
ECX		= 0x08
EDX		= 0x0C
FS		= 0x10
ES		= 0x14
DS		= 0x18
EIP		= 0x1C
CS		= 0x20
EFLAGS		= 0x24
OLDESP		= 0x28
OLDSS		= 0x2C

# task_struct 中常用字段的偏移（见 include/linux/sched.h）。
state	= 0		# these are offsets into the task-struct.
counter	= 4
priority = 8
signal	= 12
sigaction = 16		# MUST be 16 (=len of sigaction)
blocked = (33*16)

# sigaction 结构内部字段偏移（见 include/signal.h）。
# offsets within sigaction
sa_handler = 0
sa_mask = 4
sa_flags = 8
sa_restorer = 12

# Linux 0.11 内建的系统调用总数。
nr_system_calls = 72

/*
 * Ok, I get parallel printer interrupts while using the floppy for some
 * strange reason. Urgel. Now I just ignore them.
 */

# 声明供中断描述符表和 C 模块使用的全局入口。
.globl _system_call,_sys_fork,_timer_interrupt,_sys_execve
.globl _hd_interrupt,_floppy_interrupt,_parallel_interrupt
.globl _device_not_available, _coprocessor_error

.align 2
# 非法系统调用号：在 eax 中返回 -1，然后直接从中断返回。
bad_sys_call:
	movl $-1,%eax
	iret
.align 2
# 重新调度入口：先把 ret_from_sys_call 作为“返回地址”压栈，
# 这样 schedule() 执行完后会继续完成信号检查和现场恢复。
reschedule:
	pushl $ret_from_sys_call
	jmp _schedule
.align 2
# int 0x80 -- Linux 系统调用入口；eax 中是系统调用号，
# ebx/ecx/edx 依次传递最多三个参数。
# call _sys_call_table(,%eax,4) 以 eax 为索引从 sys_call_table 取函数地址；
# 返回值先压栈保存，随后检查当前进程是否因状态变化或时间片耗尽而需要调度。
_system_call:
	cmpl $nr_system_calls-1,%eax
	ja bad_sys_call
	push %ds
	push %es
	push %fs
	pushl %edx
	pushl %ecx		# push %ebx,%ecx,%edx as parameters
	pushl %ebx		# to the system call
	movl $0x10,%edx		# set up ds,es to kernel space
	mov %dx,%ds
	mov %dx,%es
	movl $0x17,%edx		# fs points to local data space
	mov %dx,%fs
	call _sys_call_table(,%eax,4)
	pushl %eax
	movl _current,%eax
	cmpl $0,state(%eax)		# state
	jne reschedule
	cmpl $0,counter(%eax)		# counter
	je reschedule
# 系统调用及部分中断处理后的公共返回路径：
# 跳过 task[0]，并要求原代码段/栈段表明是从用户态进入的，
# 才计算未被阻塞的最低编号信号并调用 do_signal() 处理。
# 最后恢复所有保存的寄存器并执行 iret。
ret_from_sys_call:
	movl _current,%eax		# task[0] cannot have signals
	cmpl _task,%eax
	je 3f
	cmpw $0x0f,CS(%esp)		# was old code segment supervisor ?
	jne 3f
	cmpw $0x17,OLDSS(%esp)		# was stack segment = 0x17 ?
	jne 3f
	movl signal(%eax),%ebx
	movl blocked(%eax),%ecx
	notl %ecx
	andl %ebx,%ecx
	bsfl %ecx,%ecx
	je 3f
	btrl %ecx,%ebx
	movl %ebx,signal(%eax)
	incl %ecx
	pushl %ecx
	call _do_signal
	popl %eax
3:	popl %eax
	popl %ebx
	popl %ecx
	popl %edx
	pop %fs
	pop %es
	pop %ds
	iret

.align 2
# int 16 -- 协处理器错误异常；保存现场、设置段寄存器，
# 把 ret_from_sys_call 压栈作为返回地址后跳到 math_error。
_coprocessor_error:
	push %ds
	push %es
	push %fs
	pushl %edx
	pushl %ecx
	pushl %ebx
	pushl %eax
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	movl $0x17,%eax
	mov %ax,%fs
	pushl $ret_from_sys_call
	jmp _math_error

.align 2
# int 7 -- 设备不可用（协处理器未就绪）。
# 清除 TS 后检查 CR0 的 EM 位：未启用仿真时恢复协处理器状态；
# 启用仿真时额外保存 ebp/esi/edi，并调用 math_emulate。
_device_not_available:
	push %ds
	push %es
	push %fs
	pushl %edx
	pushl %ecx
	pushl %ebx
	pushl %eax
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	movl $0x17,%eax
	mov %ax,%fs
	pushl $ret_from_sys_call
	clts				# clear TS so that we can use math
	movl %cr0,%eax
	testl $0x4,%eax			# EM (math emulation bit)
	je _math_state_restore
	pushl %ebp
	pushl %esi
	pushl %edi
	call _math_emulate
	popl %edi
	popl %esi
	popl %ebp
	ret

.align 2
# int 0x20 -- 定时器中断：jiffies 加一，向 8259A 主片发送 EOI，
# 从原 CS 中取出当前特权级 CPL 作为参数调用 do_timer()，
# 然后进入 ret_from_sys_call 完成调度/信号检查。
_timer_interrupt:
	push %ds		# save ds,es and put kernel data space
	push %es		# into them. %fs is used by _system_call
	push %fs
	pushl %edx		# we save %eax,%ecx,%edx as gcc doesn't
	pushl %ecx		# save those across function calls. %ebx
	pushl %ebx		# is saved as we use that in ret_sys_call
	pushl %eax
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	movl $0x17,%eax
	mov %ax,%fs
	incl _jiffies
	movb $0x20,%al		# EOI to interrupt controller #1
	outb %al,$0x20
	movl CS(%esp),%eax
	andl $3,%eax		# %eax is CPL (0 or 3, 0=supervisor)
	pushl %eax
	call _do_timer		# 'do_timer(long CPL)' does everything from
	addl $4,%esp		# task switching to accounting ...
	jmp ret_from_sys_call

.align 2
# sys_execve 的低级入口：把栈中保存的用户 EIP 地址传给 do_execve()，
# 供其读取可执行文件路径和参数指针。
_sys_execve:
	lea EIP(%esp),%eax
	pushl %eax
	call _do_execve
	addl $4,%esp
	ret

.align 2
# sys_fork 的低级入口：先调用 find_empty_process() 取得 pid，
# 若成功则把寄存器和 pid 压栈，调用 copy_process() 创建子进程。
_sys_fork:
	call _find_empty_process
	testl %eax,%eax
	js 1f
	push %gs
	pushl %esi
	pushl %edi
	pushl %ebp
	pushl %eax
	call _copy_process
	addl $20,%esp
1:	ret

# int 0x2e -- 硬盘中断：向 8259A 从片/主片发送 EOI 后，
# 原子取出 do_hd 处理函数指针；为 NULL 时使用 unexpected_hd_interrupt。
_hd_interrupt:
	pushl %eax
	pushl %ecx
	pushl %edx
	push %ds
	push %es
	push %fs
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	movl $0x17,%eax
	mov %ax,%fs
	movb $0x20,%al
	outb %al,$0xA0		# EOI to interrupt controller #1
	jmp 1f			# give port chance to breathe
1:	jmp 1f
1:	xorl %edx,%edx
	xchgl _do_hd,%edx
	testl %edx,%edx
	jne 1f
	movl $_unexpected_hd_interrupt,%edx
1:	outb %al,$0x20
	call *%edx		# "interesting" way of handling intr.
	pop %fs
	pop %es
	pop %ds
	popl %edx
	popl %ecx
	popl %eax
	iret

# int 0x26 -- 软盘中断：向 8259A 主片发送 EOI，取出 do_floppy 函数指针；
# 为 NULL 时使用 unexpected_floppy_interrupt。
_floppy_interrupt:
	pushl %eax
	pushl %ecx
	pushl %edx
	push %ds
	push %es
	push %fs
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	movl $0x17,%eax
	mov %ax,%fs
	movb $0x20,%al
	outb %al,$0x20		# EOI to interrupt controller #1
	xorl %eax,%eax
	xchgl _do_floppy,%eax
	testl %eax,%eax
	jne 1f
	movl $_unexpected_floppy_interrupt,%eax
1:	call *%eax		# "interesting" way of handling intr.
	pop %fs
	pop %es
	pop %ds
	popl %edx
	popl %ecx
	popl %eax
	iret

# 并行口中断在这里被忽略，只向主 8259A 发送 EOI 后返回。
_parallel_interrupt:
	pushl %eax
	movb $0x20,%al
	outb %al,$0x20
	popl %eax
	iret
