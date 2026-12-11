#ifndef _STDDEF_H
#define _STDDEF_H

/*
 * 标准定义头文件（standard definition）：主要存放一些标准定义的类型和宏。
 * 本内核 0.11 中很少使用该文件。
 */
#ifndef _PTRDIFF_T
#define _PTRDIFF_T
typedef long ptrdiff_t; // 两个指针相减结果的类型
#endif

#ifndef _SIZE_T
#define _SIZE_T
typedef unsigned long size_t; // sizeof 操作符返回的类型
#endif

#undef NULL // 先取消先前的定义，防止冲突
#define NULL ((void *)0) // 空指针

/* 计算某成员在结构类型中的偏移位置：返回成员从结构开始处算起的字节偏移量。
   这里使用了一个技巧：把整数 0 强制转换为 TYPE 类型的指针，再取其 MEMBER 成员的地址。 */
#define offsetof(TYPE, MEMBER) ((size_t) &((TYPE *)0)->MEMBER)

#endif
