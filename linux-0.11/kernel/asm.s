/*
 *  linux/kernel/asm.s
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * asm.s contains the low-level code for most hardware faults.
 * page_exception is handled by the mm, so that isn't here. This
 * file also handles (hopefully) fpu-exceptions due to TS-bit, as
 * the fpu must be properly saved/resored. This hasn't been tested.
 */

/*
 * 中文说明：本文件实现大多数硬件异常（故障/陷阱）的低级汇编入口。
 * 页异常由内存管理模块处理，因此不在这里；这里还包含由 TS 位引起的
 * FPU 异常的入口，调用 traps.c 中的 C 函数完成实际处理。
 *
 * CPU 进入异常时会自动压栈 EFLAGS、CS、EIP（特权级变化时还包括旧
 * ESP/SS）；部分异常还会由 CPU 压入错误码。下面各入口先把处理函数
 * 地址和所有寄存器按约定压栈、切换到内核数据段，再调用相应的 C 函数；
 * 返回后恢复寄存器并执行 iret 回到被中断的程序。
 */

.globl _divide_error,_debug,_nmi,_int3,_overflow,_bounds,_invalid_op
.globl _double_fault,_coprocessor_segment_overrun
.globl _invalid_TSS,_segment_not_present,_stack_segment
.globl _general_protection,_coprocessor_error,_irq13,_reserved

# 这些符号是供 traps.c 中 trap_init() 安装到中断描述符表中的异常入口。

# int 0 -- 除零错误；CPU 不压入错误码。
# 先把 C 处理函数地址压栈，再进入无错误码异常的公共入口。
_divide_error:
	pushl $_do_divide_error
# 无错误码异常的公共入口：用 xchg 把处理函数地址放入 eax，
# 原 eax 的值留在栈上；随后保存各寄存器，并压入 0 作为占位错误码。
# lea 44(%esp),%edx 取得栈中保存的原 EIP 地址，作为 C 函数的第一个参数。
no_error_code:
	xchgl %eax,(%esp)
	pushl %ebx
	pushl %ecx
	pushl %edx
	pushl %edi
	pushl %esi
	pushl %ebp
	push %ds
	push %es
	push %fs
	pushl $0		# "error code"
	lea 44(%esp),%edx
	pushl %edx
	movl $0x10,%edx
	mov %dx,%ds
	mov %dx,%es
	mov %dx,%fs
	call *%eax
	addl $8,%esp
	pop %fs
	pop %es
	pop %ds
	popl %ebp
	popl %esi
	popl %edi
	popl %edx
	popl %ecx
	popl %ebx
	popl %eax
	iret

# int 1 -- 调试异常（陷阱/故障）；CPU 不压入错误码。
# 注意这里沿用 _do_int3 作为 C 处理函数入口。
_debug:
	pushl $_do_int3		# _do_debug
	jmp no_error_code

# int 2 -- 非屏蔽中断；不属于硬件故障，但共用同一现场保存路径。
_nmi:
	pushl $_do_nmi
	jmp no_error_code

# int 3 -- 断点指令产生的陷阱；CPU 不压入错误码。
_int3:
	pushl $_do_int3
	jmp no_error_code

# int 4 -- INTO 指令触发的溢出陷阱；CPU 不压入错误码。
_overflow:
	pushl $_do_overflow
	jmp no_error_code

# int 5 -- BOUND 指令越界检查故障；CPU 不压入错误码。
_bounds:
	pushl $_do_bounds
	jmp no_error_code

# int 6 -- 非法操作码故障；CPU 不压入错误码。
_invalid_op:
	pushl $_do_invalid_op
	jmp no_error_code

# int 9 -- 协处理器段越界；CPU 不压入错误码。
_coprocessor_segment_overrun:
	pushl $_do_coprocessor_segment_overrun
	jmp no_error_code

# int 15 -- Intel 保留项；Linux 提供统一处理入口。
_reserved:
	pushl $_do_reserved
	jmp no_error_code

# int 45 (0x2d) -- Linux 设置的 80387 协处理器中断。
# 先清除协处理器 BUSY 标志，再向 8259A 主片和从片发送 EOI，
# 然后转入 system_call.s 中的 coprocessor_error 处理。
_irq13:
	pushl %eax
	xorb %al,%al
	outb %al,$0xF0
	movb $0x20,%al
	outb %al,$0x20
	jmp 1f
1:	jmp 1f
1:	outb %al,$0xA0
	popl %eax
	jmp _coprocessor_error

# int 8 -- 双重故障；与其他异常不同，CPU 会压入错误码。
_double_fault:
	pushl $_do_double_fault
# 带错误码异常的公共入口：把栈上的错误码与 eax 交换、处理函数地址与
# ebx 交换，随后保存其余寄存器；压入错误码和 lea 44(%esp) 得到的原
# EIP 地址，作为 C 函数的两个参数（栈指针、错误码）。
error_code:
	xchgl %eax,4(%esp)		# error code <-> %eax
	xchgl %ebx,(%esp)		# &function <-> %ebx
	pushl %ecx
	pushl %edx
	pushl %edi
	pushl %esi
	pushl %ebp
	push %ds
	push %es
	push %fs
	pushl %eax			# error code
	lea 44(%esp),%eax		# offset
	pushl %eax
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	mov %ax,%fs
	call *%ebx
	addl $8,%esp
	pop %fs
	pop %es
	pop %ds
	popl %ebp
	popl %esi
	popl %edi
	popl %edx
	popl %ecx
	popl %ebx
	popl %eax
	iret

# int 10 -- 无效 TSS：任务切换时 TSS 无效，CPU 压入错误码。
_invalid_TSS:
	pushl $_do_invalid_TSS
	jmp error_code

# int 11 -- 段不存在；CPU 压入错误码。
_segment_not_present:
	pushl $_do_segment_not_present
	jmp error_code

# int 12 -- 堆栈段异常；CPU 压入错误码。
_stack_segment:
	pushl $_do_stack_segment
	jmp error_code

# int 13 -- 一般保护异常；CPU 压入错误码。
_general_protection:
	pushl $_do_general_protection
	jmp error_code

# int 7（设备不可用）、int 14（页异常）、int 16（协处理器错误）、
# int 0x20（定时器中断）和 int 0x80（系统调用）的入口分别在
# system_call.s 和 mm/page.s 中实现。
