/*
 *  linux/lib/errno.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 出错号变量 errno：当库函数或系统调用失败时，把出错码存入该变量。
 * 各出错码的符号常数定义参见 include/errno.h；用户程序在调用失败后
 * 可读取 errno 来判断具体错误原因。
 */
int errno;
