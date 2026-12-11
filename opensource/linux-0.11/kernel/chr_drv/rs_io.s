/*
 *  linux/kernel/rs_io.s
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *	rs_io.s
 *
 * This module implements the rs232 io interrupts.
 */
# 本模块实现 RS-232 串行口的中断处理。UART 产生中断的原因有四类：
# MODEM 状态变化、线路状态变化、接收到字符、发送保持寄存器空需要发送字符。
# 前两类读相应状态寄存器即可清除中断；接收字符放入 read_q 后调用 do_tty_interrupt；
# 发送字符则从 write_q 取一个写到 UART，队列空时关闭发送中断。

.text
.globl _rs1_interrupt,_rs2_interrupt

# 环形缓冲区大小必须是 2 的幂，并且要与 tty_io.c 中的 TTY_BUF_SIZE 一致。
size	= 1024				/* must be power of two !
					   and must match the value
					   in tty_io.c!!! */

/* these are the offsets into the read/write buffer structures */
# 以下是 include/linux/tty.h 中 tty_queue 结构的字段偏移。
# rs_addr 对应 data 字段，对串行口来说保存 I/O 端口基址（0x3f8 或 0x2f8）。
rs_addr = 0
# 环形缓冲区中写指针 head 的偏移。
head = 4
# 环形缓冲区中读指针 tail 的偏移。
tail = 8
# 等待该队列的进程链表头偏移。
proc_list = 12
# 缓冲区首地址偏移。
buf = 16

# 写队列中剩余字符数不超过 256 时，中断处理程序会唤醒等待写入的进程。
startup	= 256		/* chars left in write queue when we restart it */

/*
 * These are the actual interrupt routines. They look where
 * the interrupt is coming from, and take appropriate action.
 */
# 两个入口分别压入对应串口读写队列指针表项的地址，然后进入公共处理过程。
.align 2
# 串口 1 中断入口：压入 tty_table[1] 的读写队列指针项（tty_io.c 中表的第 4、5 项）。
_rs1_interrupt:
	pushl $_table_list+8
	jmp rs_int
.align 2
# 串口 2 中断入口：压入 tty_table[2] 的读写队列指针项（tty_io.c 中表的第 6、7 项）。
_rs2_interrupt:
	pushl $_table_list+16
# 公共中断处理过程：保存现场，读中断标识寄存器并分派处理。
rs_int:
	pushl %edx
	pushl %ecx
	pushl %ebx
	pushl %eax
	push %es
	push %ds		/* as this is an interrupt, we cannot */
	pushl $0x10		/* know that bs is ok. Load it */
	pop %ds
	pushl $0x10
	pop %es
	# 从堆栈取回 _table_list 中对应串口的项，再取出队列结构地址和端口基址。
	movl 24(%esp),%edx
	movl (%edx),%edx
	movl rs_addr(%edx),%edx
	# 端口基址加 2 即中断标识寄存器 IIR 的端口地址。
	addl $2,%edx		/* interrupt ident. reg */
rep_int:
	xorl %eax,%eax
	# 读 IIR，判断本次中断来源。
	inb %dx,%al
	# bit0=1 表示已无待处理中断，可以退出。
	testb $1,%al
	jne end
	# 中断类型编码应不大于 5；大于 5 属于异常情况，直接退出。
	cmpb $6,%al		/* this shouldn't happen, but ... */
	ja end
	# 把队列指针表项地址保存到 ecx，供各处理子程序使用。
	movl 24(%esp),%ecx
	pushl %edx
	# 恢复端口基址，供处理子程序访问数据/状态寄存器。
	subl $2,%edx
	# 按中断类型编码查转移表；编码已是 2 的倍数且 bit0 为 0，故每项 2 字节。
	call jmp_table(,%eax,2)		/* NOTE! not *4, bit0 is 0 already */
	popl %edx
	# 处理完一种中断后再次读 IIR，直到所有中断都被清除。
	jmp rep_int
# 向 8259A 发送中断结束命令 EOI，然后恢复寄存器并返回。
end:	movb $0x20,%al
	outb %al,$0x20		/* EOI */
	pop %ds
	pop %es
	popl %eax
	popl %ebx
	popl %ecx
	popl %edx
	addl $4,%esp		# jump over _table_list entry
	iret

# 四种中断类型的处理入口：MODEM 状态、发送字符、接收字符、线路状态。
jmp_table:
	.long modem_status,write_char,read_char,line_status

# MODEM 状态变化引起的中断：读 MODEM 状态寄存器（端口基址+6）以清除中断。
.align 2
modem_status:
	addl $6,%edx		/* clear intr by reading modem status reg */
	inb %dx,%al
	ret

# 线路状态变化引起的中断：读线路状态寄存器（端口基址+5）以清除中断。
.align 2
line_status:
	addl $5,%edx		/* clear intr by reading line status reg. */
	inb %dx,%al
	ret

# 接收到字符引起的中断：把字符存入 read_q，再交给 tty 的规范化处理。
.align 2
read_char:
	# 从接收缓冲寄存器 RBR 读入一个字符。
	inb %dx,%al
	# 由队列指针表项地址换算出 tty 号：每项 8 字节，右移 3 位。
	movl %ecx,%edx
	subl $_table_list,%edx
	shrl $3,%edx
	# 取对应 tty 的读队列结构地址。
	movl (%ecx),%ecx		# read-queue
	# 把字符写到读队列 head 指向的位置，并推进 head（环形队列按 size-1 取模）。
	movl head(%ecx),%ebx
	movb %al,buf(%ecx,%ebx)
	incl %ebx
	andl $size-1,%ebx
	# 若 head 追上 tail，说明队列已满，放弃更新 head（丢弃刚读入的字符）。
	cmpl tail(%ecx),%ebx
	je 1f
	movl %ebx,head(%ecx)
	# 以 tty 号为参数调用 do_tty_interrupt()，最终调用 copy_to_cooked()。
1:	pushl %edx
	call _do_tty_interrupt
	addl $4,%esp
	ret

# 发送保持寄存器空引起的中断：从 write_q 取一个字符写到 UART。
.align 2
write_char:
	# 取对应 tty 的写队列结构地址。
	movl 4(%ecx),%ecx		# write-queue
	# head-tail 即当前队列中的字符数（按缓冲区大小取模）。
	movl head(%ecx),%ebx
	subl tail(%ecx),%ebx
	andl $size-1,%ebx		# nr chars in queue
	# 队列为空，转去关闭发送中断。
	je write_buffer_empty
	# 剩余字符不多于 startup 时，唤醒等待向该队列写数据的进程。
	cmpl $startup,%ebx
	ja 1f
	movl proc_list(%ecx),%ebx	# wake up sleeping process
	testl %ebx,%ebx			# is there any?
	je 1f
	movl $0,(%ebx)
	# 从 tail 取出一个字符写到发送保持寄存器，并推进 tail。
1:	movl tail(%ecx),%ebx
	movb buf(%ecx,%ebx),%al
	outb %al,%dx
	incl %ebx
	andl $size-1,%ebx
	movl %ebx,tail(%ecx)
	# 若 tail 追上 head，队列已空，转去关闭发送中断。
	cmpl head(%ecx),%ebx
	je write_buffer_empty
	ret
# 写队列已空：唤醒等待者，并清除 IER 中的发送中断允许位，避免空队列反复中断。
.align 2
write_buffer_empty:
	# 仍先唤醒可能等待该队列空出的进程。
	movl proc_list(%ecx),%ebx	# wake up sleeping process
	testl %ebx,%ebx			# is there any?
	je 1f
	movl $0,(%ebx)
	# edx 此时是端口基址，加 1 得到中断允许寄存器 IER 端口。
1:	incl %edx
	inb %dx,%al
	jmp 1f
1:	jmp 1f
	# 0xd = ~0x2，清 bit1 即禁止发送保持寄存器空中断。
1:	andb $0xd,%al		/* disable transmit interrupt */
	outb %al,%dx
	ret
