/*
 *  linux/kernel/vsprintf.c
 *
 *  (C) 1991  Linus Torvalds
 */

/* vsprintf.c -- Lars Wirzenius & Linus Torvalds. */
/*
 * Wirzenius wrote this portably, Torvalds fucked it up :-)
 */
/*
 * 中文说明：本文件实现内核版格式化输出函数 vsprintf()，参数用法与 C 库函数相同。
 * 由于它是从用户态库移植而来，主要涉及格式化算法，不涉及内核特有机制。
 */
#include <stdarg.h>	/* 可变参数表 va_list/va_arg 等定义 */
#include <string.h>	/* 字符串相关函数声明 */

/* we use this so that we can do without the ctype library */
/* 判断字符是否为十进制数字，避免依赖 ctype 库。 */
#define is_digit(c)	((c) >= '0' && (c) <= '9')

/**
 * skip_atoi - 从字符串中读取十进制整数
 * @s: 指向当前读取位置的指针；读取后指针随数字前移
 *
 * 连续读取十进制数字并累加成整数，遇到非数字字符停止。
 *
 * Return: 解析得到的整数。
 */
static int skip_atoi(const char **s)
{
	int i=0;

	while (is_digit(**s))
		i = i*10 + *((*s)++) - '0';
	return i;
}

/* 以下标志位控制数值转换：补零、符号、正号、空格、左对齐、前缀和小写数字。 */
#define ZEROPAD	1		/* pad with zero */
#define SIGN	2		/* unsigned/signed long */
#define PLUS	4		/* show plus */
#define SPACE	8		/* space if plus */
#define LEFT	16		/* left justified */
#define SPECIAL	32		/* 0x */
#define SMALL	64		/* use 'abcdef' instead of 'ABCDEF' */

/*
 * 32 位除法宏：用 edx:eax 除以 base，商写回 n，返回余数。
 * 参见第 4 章关于内联汇编中寄存器约束的说明。
 */
#define do_div(n,base) ({ \
int __res; \
__asm__("divl %4":"=a" (n),"=d" (__res):"0" (n),"1" (0),"r" (base)); \
__res; })

/**
 * number - 按指定进制和格式转换整数
 * @str: 输出缓冲区当前位置
 * @num: 待转换数值
 * @base: 转换进制，必须在 2..36 之间
 * @size: 字段宽度
 * @precision: 最少数字位数
 * @type: ZEROPAD、SIGN、PLUS、SPACE、LEFT、SPECIAL、SMALL 等标志位的组合
 *
 * 先处理小写字母表、补零、符号和前缀，再反向生成各位数字，按精度和字段宽度
 * 补足空格或零，最后反向写回数字。左对齐时忽略 ZEROPAD。
 *
 * Return: 写入后的字符串指针；base 非法时返回 NULL。
 */
static char * number(char * str, int num, int base, int size, int precision
	,int type)
{
	char c,sign,tmp[36];
	const char *digits="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
	int i;

	/* 小写标志改用小写字母表；左对齐时忽略补零标志。 */
	if (type&SMALL) digits="0123456789abcdefghijklmnopqrstuvwxyz";
	if (type&LEFT) type &= ~ZEROPAD;
	/* 本实现只支持 2 到 36 进制。 */
	if (base<2 || base>36)
		return 0;
	/* 确定填充字符，并根据符号和特殊前缀调整可用宽度。 */
	c = (type & ZEROPAD) ? '0' : ' ' ;
	if (type&SIGN && num<0) {
		sign='-';
		num = -num;
	} else
		sign=(type&PLUS) ? '+' : ((type&SPACE) ? ' ' : 0);
	if (sign) size--;
	if (type&SPECIAL)
		if (base==16) size -= 2;
		else if (base==8) size--;
	/* 先反向生成各位数字：0 直接写一位，其余反复除法取余。 */
	i=0;
	if (num==0)
		tmp[i++]='0';
	else while (num!=0)
		tmp[i++]=digits[do_div(num,base)];
	/* 实际数字位数少于精度时，需要在数字前补零。 */
	if (i>precision) precision=i;
	size -= precision;
	/* 非补零、非左对齐时，先在左侧填空格。 */
	if (!(type&(ZEROPAD+LEFT)))
		while(size-->0)
			*str++ = ' ';
	if (sign)
		*str++ = sign;
	/* 特殊前缀：八进制一位前导 0，十六进制加 0x。 */
	if (type&SPECIAL)
		if (base==8)
			*str++ = '0';
		else if (base==16) {
			*str++ = '0';
			*str++ = digits[33];
		}
	/* 非左对齐时按填充字符补足剩余宽度。 */
	if (!(type&LEFT))
		while(size-->0)
			*str++ = c;
	/* 按精度补零，随后反向写回各位数字。 */
	while(i<precision--)
		*str++ = '0';
	while(i-->0)
		*str++ = tmp[i];
	/* 左对齐时在右侧补齐空格。 */
	while(size-->0)
		*str++ = ' ';
	return str;
}

/**
 * vsprintf - 内核版格式化输出函数
 * @buf: 调用者提供的输出缓冲区
 * @fmt: 格式字符串
 * @args: 与 fmt 中的转换说明对应的可变参数表
 *
 * 逐字节扫描格式串：普通字符直接复制，遇到 % 后解析标志、字段宽度、精度、
 * 长度修饰符和转换字符，并调用 number() 或按字符/字符串处理。未知转换字符
 * 原样输出，最后写入结尾 NUL。
 *
 * Return: 写入的字符数，不含结尾 NUL。
 */
int vsprintf(char *buf, const char *fmt, va_list args)
{
	int len;
	int i;
	char * str;	/* 当前输出位置 */
	char *s;
	int *ip;

	int flags;		/* flags to number() */

	int field_width;	/* width of output field */
	int precision;		/* min. # of digits for integers; max
				   number of chars for from string */
	int qualifier;		/* 'h', 'l', or 'L' for integer fields */

	/* 逐字节扫描格式串；普通字符直接复制，遇到 % 开始解析转换说明。 */
	for (str=buf ; *fmt ; ++fmt) {
		if (*fmt != '%') {
			*str++ = *fmt;
			continue;
		}
			
		/* process flags */
		/* 解析 -、+、空格、#、0 等标志，结果放入 flags。 */
		flags = 0;
		repeat:
			++fmt;		/* this also skips first '%' */
			switch (*fmt) {
				case '-': flags |= LEFT; goto repeat;
				case '+': flags |= PLUS; goto repeat;
				case ' ': flags |= SPACE; goto repeat;
				case '#': flags |= SPECIAL; goto repeat;
				case '0': flags |= ZEROPAD; goto repeat;
				}
		
		/* get field width */
		/* 字段宽度可直接写在格式串中，也可用 * 从下一个参数取得。 */
		field_width = -1;
		if (is_digit(*fmt))
			field_width = skip_atoi(&fmt);
		else if (*fmt == '*') {
			/* it's the next argument */
			field_width = va_arg(args, int);
			if (field_width < 0) {
				field_width = -field_width;
				flags |= LEFT;
			}
		}

		/* get the precision */
		/* 精度由点号后的数字或 * 参数指定；负数按 0 处理。 */
		precision = -1;
		if (*fmt == '.') {
			++fmt;	
			if (is_digit(*fmt))
				precision = skip_atoi(&fmt);
			else if (*fmt == '*') {
				/* it's the next argument */
				precision = va_arg(args, int);
			}
			if (precision < 0)
				precision = 0;
		}

		/* get the conversion qualifier */
		/* 读取 h/l/L 长度修饰符；本实现保存它但并未用于区分参数宽度。 */
		qualifier = -1;
		if (*fmt == 'h' || *fmt == 'l' || *fmt == 'L') {
			qualifier = *fmt;
			++fmt;
		}

		/* 根据转换字符取参数并交给 number() 或按字符/字符串处理。 */
		switch (*fmt) {
		/* c：输出一个字符，并按字段宽度和左对齐标志补空格。 */
		case 'c':
			if (!(flags & LEFT))
				while (--field_width > 0)
					*str++ = ' ';
			*str++ = (unsigned char) va_arg(args, int);
			while (--field_width > 0)
				*str++ = ' ';
			break;

		/* s：输出字符串，精度限制输出字符数，宽度不足时补空格。 */
		case 's':
			s = va_arg(args, char *);
			len = strlen(s);
			if (precision < 0)
				precision = len;
			else if (len > precision)
				len = precision;

			if (!(flags & LEFT))
				while (len < field_width--)
					*str++ = ' ';
			for (i = 0; i < len; ++i)
				*str++ = *s++;
			while (len < field_width--)
				*str++ = ' ';
			break;

		/* o：按八进制输出无符号长整数。 */
		case 'o':
			str = number(str, va_arg(args, unsigned long), 8,
				field_width, precision, flags);
			break;

		/* p：按指针输出，默认宽度 8 且用 0 填充。 */
		case 'p':
			if (field_width == -1) {
				field_width = 8;
				flags |= ZEROPAD;
			}
			str = number(str,
				(unsigned long) va_arg(args, void *), 16,
				field_width, precision, flags);
			break;

		/* x/X：按十六进制输出，小写 x 使用小写字母表。 */
		case 'x':
			flags |= SMALL;
		case 'X':
			str = number(str, va_arg(args, unsigned long), 16,
				field_width, precision, flags);
			break;

		/* d/i/u：按十进制输出，d/i 需要带符号处理。 */
		case 'd':
		case 'i':
			flags |= SIGN;
		case 'u':
			str = number(str, va_arg(args, unsigned long), 10,
				field_width, precision, flags);
			break;

		/* n：不输出字符，把当前已生成的字符数写回参数指针。 */
		case 'n':
			ip = va_arg(args, int *);
			*ip = (str - buf);
			break;

		/* 未知转换字符原样输出；格式串以 % 结束时也输出 %。 */
		default:
			if (*fmt != '%')
				*str++ = '%';
			if (*fmt)
				*str++ = *fmt;
			else
				--fmt;
			break;
		}
	}
	/* 写入结尾 NUL，返回不含结尾符的字符数。 */
	*str = '\0';
	return str-buf;
}
