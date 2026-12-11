/*
 *  linux/lib/string.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 字符串函数库的实现文件。
 * 所有字符串操作函数实际上都已内联定义在 include/string.h 中。这里先把
 * 'extern' 和 'inline' 前缀定义为空，再包含 string.h，从而让头文件中的
 * 函数声明变成真正的外部函数定义，编译出仅包含字符串函数实现代码的目标文件。
 */

#ifndef __GNUC__  // 需要 GNU 的 C 编译器编译
#error I want gcc!
#endif

#define extern  // 定义为空，使 string.h 中的声明成为定义
#define inline  // 定义为空，生成实际的函数代码而非内联展开
#define __LIBRARY__
#include <string.h> // 字符串头文件，含所有字符串和内存操作函数的定义
