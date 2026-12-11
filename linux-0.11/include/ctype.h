/*
 * 字符类型头文件：定义了一些有关字符类型判断和转换的宏。
 * 这是标准 C 库的头文件之一，例如判断字符 c 是数字字符 isdigit(c) 还是空格 isspace(c)。
 * 处理过程中使用 lib/ctype.c 中定义的 _ctype[] 表，该表定义了 ASCII 码表中所有字符的属性
 * 和类型：字符代码作为表 _ctype[] 的索引，从中取出一个字节，即可得到相关的特定位。
 * 注意：以两个下划线开头或者一个下划线加一个大写字母开头的宏名通常保留给头文件使用。
 */
#ifndef _CTYPE_H
#define _CTYPE_H

#define _U	0x01	/* upper */   // 大写字母
#define _L	0x02	/* lower */   // 小写字母
#define _D	0x04	/* digit */   // 数字
#define _C	0x08	/* cntrl */   // 控制字符
#define _P	0x10	/* punct */   // 标点符号
#define _S	0x20	/* white space (space/lf/tab) */ // 空白字符（空格/换行/制表符）
#define _X	0x40	/* hex digit */ // 十六进制数字
#define _SP	0x80	/* hard space (0x20) */ // 硬空格（0x20）

extern unsigned char _ctype[]; // 字符特性数组表，定义在 lib/ctype.c 中
extern char _ctmp;             // 供 tolower()/toupper() 宏使用的临时字符变量

/* 以下字符判断宏通过 _ctype 表（下标 +1 跳过 EOF 项）检测字符属性 */
#define isalnum(c) ((_ctype+1)[c]&(_U|_L|_D))   // 是字母或数字
#define isalpha(c) ((_ctype+1)[c]&(_U|_L))      // 是字母
#define iscntrl(c) ((_ctype+1)[c]&(_C))         // 是控制字符
#define isdigit(c) ((_ctype+1)[c]&(_D))         // 是数字
#define isgraph(c) ((_ctype+1)[c]&(_P|_U|_L|_D))// 是可显示字符（不含空格）
#define islower(c) ((_ctype+1)[c]&(_L))         // 是小写字母
#define isprint(c) ((_ctype+1)[c]&(_P|_U|_L|_D|_SP)) // 是可打印字符（含空格）
#define ispunct(c) ((_ctype+1)[c]&(_P))         // 是标点符号
#define isspace(c) ((_ctype+1)[c]&(_S))         // 是空白字符
#define isupper(c) ((_ctype+1)[c]&(_U))         // 是大写字母
#define isxdigit(c) ((_ctype+1)[c]&(_D|_X))     // 是十六进制数字

#define isascii(c) (((unsigned) c)<=0x7f) // 是 ASCII 字符（0~127）
#define toascii(c) (((unsigned) c)&0x7f)  // 转换为 ASCII 字符（屏蔽高位）

/* 大小写转换宏：借助全局临时变量 _ctmp 保存参数值，避免多次求值 */
#define tolower(c) (_ctmp=c,isupper(_ctmp)?_ctmp-('A'-'a'):_ctmp) // 转换为小写
#define toupper(c) (_ctmp=c,islower(_ctmp)?_ctmp-('a'-'A'):_ctmp) // 转换为大写

#endif
