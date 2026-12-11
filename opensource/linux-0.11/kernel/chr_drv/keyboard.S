/*
 *  linux/kernel/keyboard.S
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 中文：键盘中断处理程序。键盘按键按下/抬起时会产生扫描码，中断服务程序从键盘
 * 控制器数据口 0x60 读出扫描码，按扫描码查 key_table 调用相应转换例程，把得到的
 * ASCII 字符或转义序列写入控制台读队列 read_q；随后调用 do_tty_interrupt()，由 tty
 * 层把输入转换成规范模式。Ctrl、Alt、Shift、Caps Lock 等修饰键状态保存在 mode 中，
 * Num/Caps/Scroll Lock 指示灯状态保存在 leds 中。
 */

/*
 *	Thanks to Alfred Leung for US keyboard patches
 *		Wolfgang Thiel for German keyboard patches
 *		Marc Corsini for the French keyboard
 */

/*
 * 中文：感谢 Alfred Leung 提供美式键盘补丁，Wolfgang Thiel 提供德式键盘补丁，
 * Marc Corsini 提供法式键盘支持。
 */

#include <linux/config.h>

.text
.globl _keyboard_interrupt

/*
 * these are for the keyboard read functions
 */
/* 中文：以下常量是键盘读队列在 tty_queue 结构中的字段偏移和缓冲区长度。 */
size	= 1024		/* must be a power of two ! And MUST be the same
			   as in tty_io.c !!!! */
head = 4
tail = 8
proc_list = 12
buf = 16

/* 中文：mode 记录特殊键按下状态：bit0/bit1 为左右 Shift，bit2/bit3 为左右 Ctrl，
 * bit4/bit5 为左右 Alt（右 Alt 即 AltGr），bit6 为 Caps Lock 状态，bit7 为 Caps 键按下。
 * leds 记录指示灯状态：bit0 为 Scroll Lock，bit1 为 Num Lock，bit2 为 Caps Lock。
 * e0 记录是否收到 0xe0（值为 1）或 0xe1（值为 2）扩展扫描码前缀。 */
mode:	.byte 0		/* caps, alt, ctrl and shift mode */
leds:	.byte 2		/* num-lock, caps, scroll-lock mode (nom-lock on) */
e0:	.byte 0

/*
 *  con_int is the real interrupt routine that reads the
 *  keyboard scan-code and converts it into the appropriate
 *  ascii character(s).
 */

/*
 * 中文：键盘中断入口（IRQ1 / INT 33）。先保存寄存器并切换到内核数据段，
 * 从 0x60 端口读取按键扫描码；若读到 0xe0/0xe1，则先记录扩展码前缀，
 * 否则以扫描码为索引调用 key_table 中的处理例程。随后通过 0x61 端口应答键盘，
 * 向 8259A 发送 EOI，并调用 do_tty_interrupt() 完成输入处理，最后恢复现场返回。
 */
_keyboard_interrupt:
	/* 中文：保存寄存器现场，并把 ds、es 设置为内核数据段 0x10。 */
	pushl %eax
	pushl %ebx
	pushl %ecx
	pushl %edx
	push %ds
	push %es
	movl $0x10,%eax
	mov %ax,%ds
	mov %ax,%es
	/* 中文：eax 用作扫描码寄存器；先清零低字节再从 0x60 端口读入。 */
	xorl %al,%al		/* %eax is scan code */
	inb $0x60,%al
	cmpb $0xe0,%al
	je set_e0
	cmpb $0xe1,%al
	je set_e1
	/* 中文：以扫描码为索引调用对应的按键处理例程。 */
	call key_table(,%eax,4)
	/* 中文：普通扫描码处理完后清除扩展码前缀标志。 */
	movb $0,e0
/* 中文：下面几步操作 0x61 端口，让键盘控制器应答按键：先置位 bit7 禁止键盘，
 * 再清位重新允许键盘，使键盘能够继续产生后续按键中断。 */
e0_e1:	inb $0x61,%al
	jmp 1f
1:	jmp 1f
1:	orb $0x80,%al		# 中文：置位 bit7，暂时禁止键盘。
	jmp 1f
1:	jmp 1f
1:	outb %al,$0x61
	jmp 1f
1:	jmp 1f
1:	andb $0x7F,%al		# 中文：清 bit7，重新允许键盘工作。
	outb %al,$0x61
	movb $0x20,%al		# 中文：向 8259A 发送中断结束命令 EOI。
	outb %al,$0x20
	pushl $0
	call _do_tty_interrupt	# 中文：把读队列中的字符转换成规范输入并处理。
	addl $4,%esp
	pop %es
	pop %ds
	popl %edx
	popl %ecx
	popl %ebx
	popl %eax
	iret
set_e0:	movb $1,e0		# 中文：收到 0xe0，记录扩展扫描码前缀。
	jmp e0_e1
set_e1:	movb $2,e0		# 中文：收到 0xe1，记录双字节扩展扫描码前缀。
	jmp e0_e1

/*
 * This routine fills the buffer with max 8 bytes, taken from
 * %ebx:%eax. (%edx is high). The bytes are written in the
 * order %al,%ah,%eal,%eah,%bl,%bh ... until %eax is zero.
 */

/*
 * 中文：把 %ebx:%eax 中最多 8 个字节写入控制台读队列。按 %al、%ah、%eal、%eah、
 * %bl、%bh 的顺序逐个取出，直到 %eax 变为 0。队列为环形缓冲区；写指针追上读指针
 * 表示缓冲区已满，此时丢弃后续字符。成功后更新写指针，并唤醒等待该队列的进程。
 */
put_queue:
	pushl %ecx
	pushl %edx
	movl _table_list,%edx		# read-queue for console
	movl head(%edx),%ecx
1:	movb %al,buf(%edx,%ecx)
	incl %ecx
	andl $size-1,%ecx	# 中文：写指针回绕，保证缓冲区长度为 2 的幂。
	cmpl tail(%edx),%ecx		# buffer full - discard everything
	je 3f
	shrdl $8,%ebx,%eax	# 中文：把下一个字节右移到 %al，继续取字符。
	je 2f
	shrl $8,%ebx
	jmp 1b
2:	movl %ecx,head(%edx)	# 中文：保存更新后的队列写指针。
	movl proc_list(%edx),%ecx
	testl %ecx,%ecx
	je 3f
	movl $0,(%ecx)		# 中文：唤醒等待该读队列的进程。
3:	popl %edx
	popl %ecx
	ret

/* 中文：处理 Ctrl/Alt 按下。0x04 对应 mode 的 Ctrl 位，0x10 对应 Alt 位；
 * 若扫描码带 0xe0 前缀，则位号左移一位（右 Ctrl/右 Alt）。 */
ctrl:	movb $0x04,%al
	jmp 1f
alt:	movb $0x10,%al
1:	cmpb $0,e0
	je 2f
	addb %al,%al
2:	orb %al,mode
	ret
/* 中文：处理 Ctrl/Alt 抬起。按 e0 前缀确定清除左键还是右键对应的 mode 位。 */
unctrl:	movb $0x04,%al
	jmp 1f
unalt:	movb $0x10,%al
1:	cmpb $0,e0
	je 2f
	addb %al,%al
2:	notb %al
	andb %al,mode
	ret

/* 中文：左右 Shift 键按下/抬起时分别置位、清除 mode 的 bit0/bit1。 */
lshift:
	orb $0x01,mode
	ret
unlshift:
	andb $0xfe,mode
	ret
rshift:
	orb $0x02,mode
	ret
unrshift:
	andb $0xfd,mode
	ret

/* 中文：处理 Caps Lock。若键已处于按下状态则忽略重复扫描码；否则翻转 leds 中的
 * Caps Lock 指示灯位和 mode 中的锁定位，并设置 mode 的 bit7 表示键已按下。
 * set_leds 通过 0x60 端口向键盘控制器发送 0xed 命令设置指示灯。 */
caps:	testb $0x80,mode
	jne 1f
	xorb $4,leds
	xorb $0x40,mode
	orb $0x80,mode
set_leds:
	call kb_wait
	movb $0xed,%al		/* set leds command */
	outb %al,$0x60
	call kb_wait
	movb leds,%al
	outb %al,$0x60
	ret
uncaps:	andb $0x7f,mode
	ret
scroll:
	xorb $1,leds
	jmp set_leds
num:	xorb $2,leds
	jmp set_leds

/*
 *  curosr-key/numeric keypad cursor keys are handled here.
 *  checking for numeric keypad etc.
 */

/*
 * 中文：处理方向键和小键盘键（扫描码 0x47~0x53）。若按下的是 Del（0x53）且
 * Ctrl 与 Alt 同时按下，则转去重启。带 0xe0 前缀、Num Lock 关闭或 Shift 按下时，
 * 生成光标移动/翻页转义序列；否则按小键盘查表取相应数字字符。
 */
cursor:
	subb $0x47,%al
	jb 1f
	cmpb $12,%al
	ja 1f
	jne cur2		/* check for ctrl-alt-del */	# 中文：扫描码 0x53（Del）时检查 Ctrl+Alt+Del。
	testb $0x0c,mode	# 中文：检查是否有 Ctrl 键按下。
	je cur2
	testb $0x30,mode	# 中文：检查是否同时有 Alt 键按下。
	jne reboot		# 中文：Ctrl+Alt+Del，转去执行重启。
cur2:	cmpb $0x01,e0		/* e0 forces cursor movement */	# 中文：0xe0 前缀表示扩展的方向键。
	je cur
	testb $0x02,leds	/* not num-lock forces cursor */	# 中文：Num Lock 关闭时按方向键处理。
	je cur
	testb $0x03,mode	/* shift forces cursor */	# 中文：Shift 按下时按方向键处理。
	jne cur
	xorl %ebx,%ebx
	movb num_table(%eax),%al	# 中文：按小键盘查表取数字字符。
	jmp put_queue
1:	ret

/* 中文：生成方向键/翻页键的 ESC [ 序列；数字键补 '~'，字符依次入队。 */
cur:	movb cur_table(%eax),%al
	cmpb $'9,%al
	ja ok_cur
	movb $'~,%ah
ok_cur:	shll $16,%eax
	movw $0x5b1b,%ax
	xorl %ebx,%ebx
	jmp put_queue

#if defined(KBD_FR)
num_table:
	.ascii "789 456 1230."
#else
num_table:
	.ascii "789 456 1230,"
#endif
cur_table:
	.ascii "HA5 DGC YB623"

/*
 * this routine handles function keys
 */

/*
 * 中文：处理功能键 F1~F12。先把按键扫描码换算为表项索引，再从 func_table 取出
 * 对应的 ESC [ [ A 等转义序列放入队列；若队列空间不足则忽略。
 */
func:
	pushl %eax
	pushl %ecx
	pushl %edx
	call _show_stat
	popl %edx
	popl %ecx
	popl %eax
	subb $0x3B,%al
	jb end_func
	cmpb $9,%al
	jbe ok_func
	subb $18,%al
	cmpb $10,%al
	jb end_func
	cmpb $11,%al
	ja end_func
ok_func:
	cmpl $4,%ecx		/* check that there is enough room */
	jl end_func
	movl func_table(,%eax,4),%eax
	xorl %ebx,%ebx
	jmp put_queue
end_func:
	ret

/*
 * function keys send F1:'esc [ [ A' F2:'esc [ [ B' etc.
 */
func_table:
	.long 0x415b5b1b,0x425b5b1b,0x435b5b1b,0x445b5b1b
	.long 0x455b5b1b,0x465b5b1b,0x475b5b1b,0x485b5b1b
	.long 0x495b5b1b,0x4a5b5b1b,0x4b5b5b1b,0x4c5b5b1b

/* 中文：各键盘布局的扫描码到字符映射表。key_map 为普通字符，shift_map 对应
 * Shift 按下，alt_map 对应 AltGr（右 Alt）；表项按扫描码 0x00~0x56 顺序排列，
 * 主要区别在于各国键盘的符号和字母布局。 */
#if	defined(KBD_FINNISH)
key_map:
	.byte 0,27
	.ascii "1234567890+'"
	.byte 127,9
	.ascii "qwertyuiop}"
	.byte 0,13,0
	.ascii "asdfghjkl|{"
	.byte 0,0
	.ascii "'zxcvbnm,.-"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '<
	.fill 10,1,0

shift_map:
	.byte 0,27
	.ascii "!\"#$%&/()=?`"
	.byte 127,9
	.ascii "QWERTYUIOP]^"
	.byte 13,0
	.ascii "ASDFGHJKL\\["
	.byte 0,0
	.ascii "*ZXCVBNM;:_"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '>
	.fill 10,1,0

alt_map:
	.byte 0,0
	.ascii "\0@\0$\0\0{[]}\\\0"
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte '~,13,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0,0,0		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte 0,0,0,0,0		/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '|
	.fill 10,1,0

#elif defined(KBD_US)

key_map:
	.byte 0,27
	.ascii "1234567890-="
	.byte 127,9
	.ascii "qwertyuiop[]"
	.byte 13,0
	.ascii "asdfghjkl;'"
	.byte '`,0
	.ascii "\\zxcvbnm,./"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '<
	.fill 10,1,0


shift_map:
	.byte 0,27
	.ascii "!@#$%^&*()_+"
	.byte 127,9
	.ascii "QWERTYUIOP{}"
	.byte 13,0
	.ascii "ASDFGHJKL:\""
	.byte '~,0
	.ascii "|ZXCVBNM<>?"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '>
	.fill 10,1,0

alt_map:
	.byte 0,0
	.ascii "\0@\0$\0\0{[]}\\\0"
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte '~,13,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0,0,0		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte 0,0,0,0,0		/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '|
	.fill 10,1,0

#elif defined(KBD_GR)

key_map:
	.byte 0,27
	.ascii "1234567890\\'"
	.byte 127,9
	.ascii "qwertzuiop@+"
	.byte 13,0
	.ascii "asdfghjkl[]^"
	.byte 0,'#
	.ascii "yxcvbnm,.-"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '<
	.fill 10,1,0


shift_map:
	.byte 0,27
	.ascii "!\"#$%&/()=?`"
	.byte 127,9
	.ascii "QWERTZUIOP\\*"
	.byte 13,0
	.ascii "ASDFGHJKL{}~"
	.byte 0,''
	.ascii "YXCVBNM;:_"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '>
	.fill 10,1,0

alt_map:
	.byte 0,0
	.ascii "\0@\0$\0\0{[]}\\\0"
	.byte 0,0
	.byte '@,0,0,0,0,0,0,0,0,0,0
	.byte '~,13,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0,0,0		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte 0,0,0,0,0		/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '|
	.fill 10,1,0


#elif defined(KBD_FR)

key_map:
	.byte 0,27
	.ascii "&{\"'(-}_/@)="
	.byte 127,9
	.ascii "azertyuiop^$"
	.byte 13,0
	.ascii "qsdfghjklm|"
	.byte '`,0,42		/* coin sup gauche, don't know, [*|mu] */
	.ascii "wxcvbn,;:!"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '<
	.fill 10,1,0

shift_map:
	.byte 0,27
	.ascii "1234567890]+"
	.byte 127,9
	.ascii "AZERTYUIOP<>"
	.byte 13,0
	.ascii "QSDFGHJKLM%"
	.byte '~,0,'#
	.ascii "WXCVBN?./\\"
	.byte 0,'*,0,32		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte '-,0,0,0,'+	/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '>
	.fill 10,1,0

alt_map:
	.byte 0,0
	.ascii "\0~#{[|`\\^@]}"
	.byte 0,0
	.byte '@,0,0,0,0,0,0,0,0,0,0
	.byte '~,13,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0
	.byte 0,0,0,0,0,0,0,0,0,0,0
	.byte 0,0,0,0		/* 36-39 */
	.fill 16,1,0		/* 3A-49 */
	.byte 0,0,0,0,0		/* 4A-4E */
	.byte 0,0,0,0,0,0,0	/* 4F-55 */
	.byte '|
	.fill 10,1,0

#else
#error "KBD-type not defined"
#endif
/*
 * do_self handles "normal" keys, ie keys that don't change meaning
 * and which have just one character returns.
 */

/*
 * 中文：处理“普通”按键。根据 mode 选择 alt_map、shift_map 或 key_map 查表得到字符；
 * Caps Lock 或 Ctrl 有效时先把 a~z 转为大写，Ctrl 有效时再把 @~_ 范围内的字符减去 64
 * 变成控制字符；左 Alt 按下时置字符最高位。最后通过 put_queue 把字符放入读队列。
 */
do_self:
	lea alt_map,%ebx
	testb $0x20,mode		/* alt-gr */	# 中文：AltGr（右 Alt）按下时选 Alt 映射表。
	jne 1f
	lea shift_map,%ebx
	testb $0x03,mode	# 中文：Shift 按下时选 Shift 映射表。
	jne 1f
	lea key_map,%ebx
1:	movb (%ebx,%eax),%al
	orb %al,%al
	je none
	testb $0x4c,mode		/* ctrl or caps */	# 中文：Caps Lock 或 Ctrl 有效时把小写字母转为大写。
	je 2f
	cmpb $'a,%al
	jb 2f
	cmpb $'},%al
	ja 2f
	subb $32,%al
2:	testb $0x0c,mode		/* ctrl */	# 中文：Ctrl 有效时把大写字母转成对应控制字符。
	je 3f
	cmpb $64,%al
	jb 3f
	cmpb $64+32,%al
	jae 3f
	subb $64,%al
3:	testb $0x10,mode		/* left alt */	# 中文：左 Alt 按下时把字符最高位置 1。
	je 4f
	orb $0x80,%al
4:	andl $0xff,%eax
	xorl %ebx,%ebx
	call put_queue
none:	ret

/*
 * minus has a routine of it's own, as a 'E0h' before
 * the scan code for minus means that the numeric keypad
 * slash was pushed.
 */
/* 中文：减号键有特殊处理：若前面收到 0xe0 前缀，这个扫描码实际表示小键盘的除号，
 * 否则按普通减号交给 do_self 处理。 */
minus:	cmpb $1,e0
	jne do_self
	movl $'/,%eax
	xorl %ebx,%ebx
	jmp put_queue

/*
 * This table decides which routine to call when a scan-code has been
 * gotten. Most routines just call do_self, or none, depending if
 * they are make or break.
 */

/*
 * 中文：按键转换表。以扫描码（含 0x80 抬起标志）为索引调用对应处理例程：
 * 普通键大多由 do_self 转换，Ctrl/Alt/Shift/Caps 等修饰键有专门例程，
 * 抬起键通常指向 none 或 unctrl/unshift 等恢复例程。
 */
key_table:
	.long none,do_self,do_self,do_self	/* 00-03 s0 esc 1 2 */
	.long do_self,do_self,do_self,do_self	/* 04-07 3 4 5 6 */
	.long do_self,do_self,do_self,do_self	/* 08-0B 7 8 9 0 */
	.long do_self,do_self,do_self,do_self	/* 0C-0F + ' bs tab */
	.long do_self,do_self,do_self,do_self	/* 10-13 q w e r */
	.long do_self,do_self,do_self,do_self	/* 14-17 t y u i */
	.long do_self,do_self,do_self,do_self	/* 18-1B o p } ^ */
	.long do_self,ctrl,do_self,do_self	/* 1C-1F enter ctrl a s */
	.long do_self,do_self,do_self,do_self	/* 20-23 d f g h */
	.long do_self,do_self,do_self,do_self	/* 24-27 j k l | */
	.long do_self,do_self,lshift,do_self	/* 28-2B { para lshift , */
	.long do_self,do_self,do_self,do_self	/* 2C-2F z x c v */
	.long do_self,do_self,do_self,do_self	/* 30-33 b n m , */
	.long do_self,minus,rshift,do_self	/* 34-37 . - rshift * */
	.long alt,do_self,caps,func		/* 38-3B alt sp caps f1 */
	.long func,func,func,func		/* 3C-3F f2 f3 f4 f5 */
	.long func,func,func,func		/* 40-43 f6 f7 f8 f9 */
	.long func,num,scroll,cursor		/* 44-47 f10 num scr home */
	.long cursor,cursor,do_self,cursor	/* 48-4B up pgup - left */
	.long cursor,cursor,do_self,cursor	/* 4C-4F n5 right + end */
	.long cursor,cursor,cursor,cursor	/* 50-53 dn pgdn ins del */
	.long none,none,do_self,func		/* 54-57 sysreq ? < f11 */
	.long func,none,none,none		/* 58-5B f12 ? ? ? */
	.long none,none,none,none		/* 5C-5F ? ? ? ? */
	.long none,none,none,none		/* 60-63 ? ? ? ? */
	.long none,none,none,none		/* 64-67 ? ? ? ? */
	.long none,none,none,none		/* 68-6B ? ? ? ? */
	.long none,none,none,none		/* 6C-6F ? ? ? ? */
	.long none,none,none,none		/* 70-73 ? ? ? ? */
	.long none,none,none,none		/* 74-77 ? ? ? ? */
	.long none,none,none,none		/* 78-7B ? ? ? ? */
	.long none,none,none,none		/* 7C-7F ? ? ? ? */
	.long none,none,none,none		/* 80-83 ? br br br */
	.long none,none,none,none		/* 84-87 br br br br */
	.long none,none,none,none		/* 88-8B br br br br */
	.long none,none,none,none		/* 8C-8F br br br br */
	.long none,none,none,none		/* 90-93 br br br br */
	.long none,none,none,none		/* 94-97 br br br br */
	.long none,none,none,none		/* 98-9B br br br br */
	.long none,unctrl,none,none		/* 9C-9F br unctrl br br */
	.long none,none,none,none		/* A0-A3 br br br br */
	.long none,none,none,none		/* A4-A7 br br br br */
	.long none,none,unlshift,none		/* A8-AB br br unlshift br */
	.long none,none,none,none		/* AC-AF br br br br */
	.long none,none,none,none		/* B0-B3 br br br br */
	.long none,none,unrshift,none		/* B4-B7 br br unrshift br */
	.long unalt,none,uncaps,none		/* B8-BB unalt br uncaps br */
	.long none,none,none,none		/* BC-BF br br br br */
	.long none,none,none,none		/* C0-C3 br br br br */
	.long none,none,none,none		/* C4-C7 br br br br */
	.long none,none,none,none		/* C8-CB br br br br */
	.long none,none,none,none		/* CC-CF br br br br */
	.long none,none,none,none		/* D0-D3 br br br br */
	.long none,none,none,none		/* D4-D7 br br br br */
	.long none,none,none,none		/* D8-DB br ? ? ? */
	.long none,none,none,none		/* DC-DF ? ? ? ? */
	.long none,none,none,none		/* E0-E3 e0 e1 ? ? */
	.long none,none,none,none		/* E4-E7 ? ? ? ? */
	.long none,none,none,none		/* E8-EB ? ? ? ? */
	.long none,none,none,none		/* EC-EF ? ? ? ? */
	.long none,none,none,none		/* F0-F3 ? ? ? ? */
	.long none,none,none,none		/* F4-F7 ? ? ? ? */
	.long none,none,none,none		/* F8-FB ? ? ? ? */
	.long none,none,none,none		/* FC-FF ? ? ? ? */

/*
 * kb_wait waits for the keyboard controller buffer to empty.
 * there is no timeout - if the buffer doesn't empty, we hang.
 */

/*
 * 中文：等待键盘控制器输入缓冲为空，即状态寄存器 0x64 的 bit1 清零；
 * 这里没有超时处理，如果控制器一直不就绪，代码会无限等待。
 */
kb_wait:
	pushl %eax
1:	inb $0x64,%al
	testb $0x02,%al
	jne 1b
	popl %eax
	ret
/*
 * This routine reboots the machine by asking the keyboard
 * controller to pulse the reset-line low.
 */

/*
 * 中文：通过键盘控制器向复位线发低脉冲重启机器。写 0x472=0x1234 使启动时跳过
 * 内存检测；向 0x64 端口写 0xfc 拉低复位线和 A20，随后进入死循环等待重启。
 */
reboot:
	call kb_wait
	movw $0x1234,0x472	/* don't do memory check */
	movb $0xfc,%al		/* pulse reset and A20 low */
	outb %al,$0x64
die:	jmp die
