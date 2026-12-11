#ifndef _STDARG_H
#define _STDARG_H

/*
 * 标准参数头文件：以宏的形式定义变量参数列表。
 * C 语言允许自定义参数数目可变的函数，为访问这些可变参数就需要本文件中的宏。
 * 主要定义了一个类型 va_list 和三个宏 va_start、va_arg、va_end，用于
 * vsprintf、vprintf、vfprintf 等函数（相关说明参见 kernel/vsprintf.c）。
 */
typedef char *va_list; // 定义 va_list 为字符指针类型

/* 下面英文注释大意为：类型为 TYPE 的参数在参数列表中所需要的空间容量，
   TYPE 也可以是使用其类型的一个表达式。 */
/* 定义按 int 长度（4 字节）取整后的 TYPE 类型字节长度 */
#define __va_rounded_size(TYPE)  \
  (((sizeof (TYPE) + sizeof (int) - 1) / sizeof (int)) * sizeof (int))

/* 初始化指针 AP，使其指向传给函数的可变参数表的第一个参数。
   在第一次调用 va_arg 或 va_end 之前必须先调用 va_start。
   LASTARG 是函数定义中最右边参数的标识符（即 "..." 左边的那个参数）：
   取其地址并加上其宽度值后，AP 即指向可变参数表中的第一个参数。
   __builtin_saveregs() 在 gcc 库 libgcc 中定义，用于保存寄存器（sparc 平台需要）。 */
#ifndef __sparc__
#define va_start(AP, LASTARG) 						\
 (AP = ((char *) &(LASTARG) + __va_rounded_size (LASTARG)))
#else
#define va_start(AP, LASTARG) 						\
 (__builtin_saveregs (),						\
  AP = ((char *) &(LASTARG) + __va_rounded_size (LASTARG)))
#endif

void va_end (va_list);		/* Defined in gnulib */ // 由 gnulib 定义
#define va_end(AP) // 结束可变参数表的访问（本实现中为空操作）

/* 取下一个 TYPE 类型的参数：先把 AP 前移一个 TYPE 的空间，再取回原位置处的参数值 */
#define va_arg(AP, TYPE)						\
 (AP += __va_rounded_size (TYPE),					\
  *((TYPE *) (AP - __va_rounded_size (TYPE))))

#endif /* _STDARG_H */
