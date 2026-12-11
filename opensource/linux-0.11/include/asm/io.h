/*
 * 本文件定义了对硬件 I/O 端口进行操作的宏函数：outb()、inb()、outb_p() 和 inb_p()。
 * 前两个与后两个的主要区别在于后者在指令序列中使用 jmp 指令进行短暂延时。
 */

/*
 * 端口字节输出函数。
 * 参数：value - 要输出的值；port - 端口。
 */
#define outb(value,port) \
__asm__ ("outb %%al,%%dx"::"a" (value),"d" (port))


/*
 * 端口字节读函数。
 * 参数：port - 端口。返回读取的字节。
 */
#define inb(port) ({ \
unsigned char _v; /* 返回变量 v。 */\
__asm__ volatile ("inb %%dx,%%al":"=a" (_v):"d" (port)); \
_v; \
})

/*
 * 带延迟的端口字节输出函数，使用两条跳转指令来延迟一会。
 * 参数：value - 要输出的值；port - 端口。
 */
#define outb_p(value,port) \
__asm__ ("outb %%al,%%dx\n" \
		"\tjmp 1f\n" /* 向前转到标号 1 处（即下一条指令处）。 */\
		"1:\tjmp 1f\n" /* 向前转到标号 1 处。 */\
		"1:"::"a" (value),"d" (port))

/*
 * 带延迟的端口字节读函数，使用两条跳转指令来延迟一会。
 * 参数：port - 端口。返回读取的字节。
 */
#define inb_p(port) ({ \
unsigned char _v; /* 返回变量 v。 */\
__asm__ volatile ("inb %%dx,%%al\n" \
	"\tjmp 1f\n" /* 向前转到标号 1 处（即下一条指令处）。 */\
	"1:\tjmp 1f\n" /* 向前转到标号 1 处。 */\
	"1:":"=a" (_v):"d" (port)); \
_v; \
})
