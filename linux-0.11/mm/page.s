/*
 *  linux/mm/page.s
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * page.s contains the low-level page-exception code.
 * the real work is done in mm.c
 *
 * 中文说明：page.s 是页异常（int 14）的底层入口。
 * CPU 进入异常时会把 error_code 压栈，并把出错的线性地址放入 CR2；
 * error_code 的 P 位为 0 表示缺页，为 1 表示页存在但发生写保护。
 * 真正的处理分别由 memory.c 中的 do_no_page() 和 do_wp_page() 完成。
 */

.globl _page_fault

_page_fault:
	xchgl %eax,(%esp)		/* 栈顶原为 error_code；交换后 eax=错误码，原 eax 留在栈上 */
	pushl %ecx
	pushl %edx
	push %ds
	push %es
	push %fs
	movl $0x10,%edx			/* 内核数据段选择子 */
	mov %dx,%ds
	mov %dx,%es
	mov %dx,%fs
	movl %cr2,%edx			/* CR2 保存触发页异常的线性地址 */
	pushl %edx			/* C 处理函数参数：address */
	pushl %eax			/* C 处理函数参数：error_code */
	testl $1,%eax			/* 测试 P 位 */
	jne 1f
	call _do_no_page		/* P=0：页不存在，进入缺页处理 */
	jmp 2f
1:	call _do_wp_page		/* P=1：页存在但只读，进入写时复制处理 */
2:	addl $8,%esp			/* 丢弃 address 和 error_code 两个参数 */
	pop %fs
	pop %es
	pop %ds
	popl %edx
	popl %ecx
	popl %eax			/* 恢复异常发生前的 eax */
	iret
