/*
 * 读取 FS 段中指定地址处的字节。
 * 参数：addr - 指定的内存地址。
 * %0 - 返回的字节值 _v；%1 - 内存地址 addr。
 * 返回：内存中 FS:[addr] 处的字节值。
 * 第 3 行定义了寄存器变量 _v，便于高效读写操作。
 */
extern inline unsigned char get_fs_byte(const char * addr)
{
	unsigned register char _v;

	__asm__ ("movb %%fs:%1,%0":"=r" (_v):"m" (*addr));
	return _v;
}

/*
 * 读取 FS 段中指定地址处的字。
 * 参数：addr - 指定的内存地址。
 * %0 - 返回的字值 _v；%1 - 内存地址 addr。
 * 返回：内存中 FS:[addr] 处的字值。
 */
extern inline unsigned short get_fs_word(const unsigned short *addr)
{
	unsigned short _v;

	__asm__ ("movw %%fs:%1,%0":"=r" (_v):"m" (*addr));
	return _v;
}

/*
 * 读取 FS 段中指定地址处的长字（4 字节）。
 * 参数：addr - 指定的内存地址。
 * %0 - 返回的长字值 _v；%1 - 内存地址 addr。
 * 返回：内存中 FS:[addr] 处的长字值。
 */
extern inline unsigned long get_fs_long(const unsigned long *addr)
{
	unsigned long _v;

	__asm__ ("movl %%fs:%1,%0":"=r" (_v):"m" (*addr)); \
	return _v;
}

/*
 * 将一个字节存入 FS 段中指定地址处。
 * 参数：val - 字节值；addr - 内存地址。
 * %0 - 寄存器中的字节值 val；%1 - 内存地址 addr。
 */
extern inline void put_fs_byte(char val,char *addr)
{
__asm__ ("movb %0,%%fs:%1"::"r" (val),"m" (*addr));
}

/*
 * 将一个字存入 FS 段中指定地址处。
 * 参数：val - 字值；addr - 内存地址。
 * %0 - 寄存器中的字值 val；%1 - 内存地址 addr。
 */
extern inline void put_fs_word(short val,short * addr)
{
__asm__ ("movw %0,%%fs:%1"::"r" (val),"m" (*addr));
}

/*
 * 将一个长字存入 FS 段中指定地址处。
 * 参数：val - 长字值；addr - 内存地址。
 * %0 - 寄存器中的长字值 val；%1 - 内存地址 addr。
 */
extern inline void put_fs_long(unsigned long val,unsigned long * addr)
{
__asm__ ("movl %0,%%fs:%1"::"r" (val),"m" (*addr));
}

/*
 * Someone who knows GNU asm better than I should double check the followig.
 * It seems to work, but I don't know if I'm doing something subtly wrong.
 * --- TYT, 11/24/91
 * [ nothing wrong here, Linus ]
 */
/*
 * 更熟悉 GNU asm 的人应该复查下面的代码。它似乎能工作，但我不确定是否哪里悄悄写错了。
 * --- TYT，1991 年 11 月 24 日
 * [这里没有问题，Linus]
 */

/*
 * 取 FS 段寄存器值（段选择符）。
 * 返回：FS 段寄存器值。
 */
extern inline unsigned long get_fs() 
{
	unsigned short _v;
	__asm__("mov %%fs,%%ax":"=a" (_v):);
	return _v;
}

/*
 * 取 DS 段寄存器值。
 * 返回：DS 段寄存器值。
 */
extern inline unsigned long get_ds() 
{
	unsigned short _v;
	__asm__("mov %%ds,%%ax":"=a" (_v):);
	return _v;
}

/*
 * 设置 FS 段寄存器。
 * 参数：val - 段值（选择符）。
 */
extern inline void set_fs(unsigned long val)
{
	__asm__("mov %0,%%fs"::"a" ((unsigned short) val));
}

