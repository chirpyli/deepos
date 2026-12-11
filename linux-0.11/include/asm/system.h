/*
 * 进入用户模式执行。
 * 该宏利用 IRET 指令实现从内核模式进入到初始化进程 0（task 0）中继续执行。
 * 做法是先在内核栈上构造一个中断返回帧（依次为 SS、ESP、EFLAGS、CS、EIP），
 * 再执行 iret 切换到用户态；返回到标号 1 后重新设置各数据段寄存器。
 * iret是中断返回指令（Interrupt Return）
 */
#define move_to_user_mode() \
__asm__ ("movl %%esp,%%eax\n\t" /* 将当前内核栈指针 ESP 保存到 EAX 寄存器中。 */\
	"pushl $0x17\n\t" /* 先将用户态堆栈段选择符 0x17（SS）压栈。 */\
	"pushl %%eax\n\t" /* 再把保存的原 ESP 压栈，作为返回后的用户栈指针。 */\
	"pushfl\n\t" /* 将标志寄存器 EFLAGS 的内容压栈。 */\
	"pushl $0x0f\n\t" /* 将用户态代码段选择符 0x0f（CS）压栈。 */\
	"pushl $1f\n\t" /* 将下面标号 1 处的偏移地址（EIP）压栈。 */\
	"iret\n" /* 执行中断返回指令，按中断返回帧切换到用户态并跳转到标号 1 处。 */\
	"1:\tmovl $0x17,%%eax\n\t" /* 标号 1：此时已在用户态运行任务 0；把用户数据段选择符 0x17 放入 EAX。 */\
	"movw %%ax,%%ds\n\t" /* 初始化 DS 指向用户数据段。 */\
	"movw %%ax,%%es\n\t" /* 初始化 ES 指向用户数据段。 */\
	"movw %%ax,%%fs\n\t" /* 初始化 FS 指向用户数据段。 */\
	"movw %%ax,%%gs" /* 初始化 GS 指向用户数据段。 */\
	:::"ax") /* 通知编译器 EAX 寄存器会被修改。 */

#define sti() __asm__ ("sti"::)	/* 开中断：置位 EFLAGS 中的 IF 标志，允许 CPU 响应可屏蔽中断（NMI 不受影响） */
#define cli() __asm__ ("cli"::)	/* 关中断：清除 EFLAGS 中的 IF 标志，禁止 CPU 响应可屏蔽中断（NMI 不受影响） */
#define nop() __asm__ ("nop"::)	/* 空操作：执行一条 nop 指令，常用于短暂延时 */

#define iret() __asm__ ("iret"::)	/* 中断返回。 */

/*
 * 设置门描述符。
 * 根据参数中的中断或异常处理过程地址 addr、门描述符类型 type 和特权级 dpl，
 * 设置位于 gate_addr 处的门描述符。下面的地址均相对于内核代码段或数据段而言。
 * 参数：gate_addr - 描述符地址；type - 描述符类型标志；dpl - 描述符特权级；addr - 偏移地址。
 * %0 - 由 dpl 和 type 组合成的类型标志字；%1 - 描述符低 4 字节地址；
 * %2 - 描述符高 4 字节地址；%3 - edx 中的程序偏移地址 addr；%4 - eax 高字中的段选择符 0x08。
 */
#define _set_gate(gate_addr,type,dpl,addr) \
__asm__ ("movw %%dx,%%ax\n\t" /* 将偏移地址低字与内核代码段选择符组合成描述符低 4 字节 EAX。 */\
	"movw %0,%%dx\n\t" /* 将类型标志字与偏移地址高字组合成描述符高 4 字节 EDX。 */\
	"movl %%eax,%1\n\t" /* 将 EAX 写入门描述符的低 4 字节。 */\
	"movl %%edx,%2" /* 将 EDX 写入门描述符的高 4 字节。 */\
	: \
	: "i" ((short) (0x8000+(dpl<<13)+(type<<8))), /* P 位为 1，并组合 DPL 与门类型。 */\
	"o" (*((char *) (gate_addr))), /* 描述符低 4 字节地址。 */\
	"o" (*(4+(char *) (gate_addr))), /* 描述符高 4 字节地址。 */\
	"d" ((char *) (addr)),"a" (0x00080000)) /* EAX 高字为内核代码段选择符 0x08。 */

/*
 * 设置中断门宏（通过中断门进入时 CPU 会自动清除 EFLAGS 的 IF 标志）。
 * 参数：n - 中断号；addr - 中断处理过程偏移地址。
 * &idt[n] 是 IDT 中中断号 n 对应项的偏移；门类型是 14，特权级是 0。
 */
#define set_intr_gate(n,addr) \
	_set_gate(&idt[n],14,0,addr)

/*
 * 设置陷阱门宏。
 * 参数：n - 中断号；addr - 中断处理过程偏移地址。
 * &idt[n] 是 IDT 中中断号 n 对应项的偏移；门类型是 15，特权级是 0。
 */
#define set_trap_gate(n,addr) \
	_set_gate(&idt[n],15,0,addr)

/*
 * 设置系统陷阱门宏。
 * 与 set_trap_gate 的特权级 0 不同，这里特权级为 3，因此所有程序都可调用相应处理过程，
 * 例如软中断、溢出出错和边界检查出错中断处理。
 * 参数：n - 中断号；addr - 中断处理过程偏移地址。
 * &idt[n] 是 IDT 中中断号 n 对应项的偏移；门类型是 15，特权级是 3。
 */
#define set_system_gate(n,addr) \
	_set_gate(&idt[n],15,3,addr)

/*
 * 设置段描述符宏（内核中未使用）。
 * 参数：gate_addr - 描述符地址；type - 描述符中类型标志；dpl - 描述符特权级；
 * base - 段的基地址；limit - 段长。
 * 段描述符格式可参照相关图示；这里分别写入描述符的低 4 字节和高 4 字节。
 */
#define _set_seg_desc(gate_addr,type,dpl,base,limit) {\
	*(gate_addr) = ((base) & 0xff000000) | \
		(((base) & 0x00ff0000)>>16) | \
		((limit) & 0xf0000) | \
		((dpl)<<13) | \
		(0x00408000) | \
		((type)<<8); /* 描述符低 4 字节。 */\
	*((gate_addr)+1) = (((base) & 0x0000ffff)<<16) | \
		((limit) & 0x0ffff); } /* 描述符高 4 字节。 */

/*
 * 在全局描述符表中设置任务状态段（TSS）或局部描述符表（LDT）描述符。
 * TSS 和 LDT 描述符的长度都设置为 104 字节。
 * 参数：n - 全局表中描述符项 n 对应的地址；addr - TSS/LDT 所在内存的基地址；
 * type - 描述符中的类型标志字节。
 * %0 - eax 中的地址 addr；%1 - 描述符项 n 的地址；%2 - 描述符项 n 的地址+2；
 * %3 - 描述符项 n 的地址+4；%4 - 描述符项 n 的地址+5；%5 - 描述符项 n 的地址+6；
 * %6 - 描述符项 n 的地址+7。
 */
#define _set_tssldt_desc(n,addr,type) \
__asm__ ("movw $104,%1\n\t" /* 将 TSS（或 LDT）长度 104 写入描述符长度位（第 0-1 字节）。 */\
	"movw %%ax,%2\n\t" /* 将基地址低字写入描述符第 2-3 字节。 */\
	"rorl $16,%%eax\n\t" /* 将基地址高字循环右移到 AX 中（低字进入高字位）。 */\
	"movb %%al,%3\n\t" /* 将基地址高字的低字节写入描述符第 4 字节。 */\
	"movb $" type ",%4\n\t" /* 将类型标志字节写入描述符第 5 字节。 */\
	"movb $0x00,%5\n\t" /* 描述符第 6 字节置 0。 */\
	"movb %%ah,%6\n\t" /* 将基地址高字的高字节写入描述符第 7 字节。 */\
	"rorl $16,%%eax" /* 再循环右移 16 位，EAX 恢复原值。 */\
	::"a" (addr), "m" (*(n)), "m" (*(n+2)), "m" (*(n+4)), /* 输入：addr 及各描述符字节地址。 */\
	 "m" (*(n+5)), "m" (*(n+6)), "m" (*(n+7)) /* 输入：描述符第 5-7 字节地址。 */\
	)

/*
 * 在全局描述符表中设置任务状态段描述符。
 * n - 该描述符的指针；addr - 描述符项中段的基地址值。类型值为 0x89。
 */
#define set_tss_desc(n,addr) _set_tssldt_desc(((char *) (n)),addr,"0x89")

/*
 * 在全局描述符表中设置局部描述符表描述符。
 * n - 该描述符的指针；addr - 描述符项中段的基地址值。类型值为 0x82。
 */
#define set_ldt_desc(n,addr) _set_tssldt_desc(((char *) (n)),addr,"0x82")
