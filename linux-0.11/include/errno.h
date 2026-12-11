#ifndef _ERRNO_H
#define _ERRNO_H

/*
 * ok, as I hadn't got any other source of information about
 * possible error numbers, I was forced to use the same numbers
 * as minix.
 * Hopefully these are posix or something. I wouldn't know (and posix
 * isn't telling me - they want $$$ for their f***ing standard).
 *
 * We don't use the _SIGN cludge of minix, so kernel returns must
 * see to the sign by themselves.
 *
 * NOTE! Remember to change strerror() if you change this file!
 */

/*
 * 上面英文注释大意为：
 * 好的，由于没有得到任何其他有关出错号的资料，只能使用与 MINIX 系统相同的出错号。
 * 希望这些出错号是 POSIX 兼容的或者在一定程度上是，但我不知道（POSIX 也没有告诉我——
 * 他们那该死的标准要收钱）。
 * 我们没有使用 MINIX 那样的 _SIGN 技巧，所以内核的返回值必须自己辨别正负号。
 * 注意！如果修改本文件，请记得同时修改 strerror()！
 *
 * 出错号头文件：定义 Linux 系统中各种出错码（出错号）的常量符号。
 * errno 变量用于在库函数或系统调用失败时存放出错号：程序从返回的 -1 得知出错后，
 * 可通过读取 errno 的值确定最后一次错误的具体原因（参见 lib/open.c 和 unistd.h）。
 */

extern int errno; // 出错号变量，定义在 lib/errno.c 中

#define ERROR		99 // 一般错误
#define EPERM		 1
#define ENOENT		 2
#define ESRCH		 3
#define EINTR		 4
#define EIO		 5
#define ENXIO		 6
#define E2BIG		 7
#define ENOEXEC		 8
#define EBADF		 9
#define ECHILD		10
#define EAGAIN		11
#define ENOMEM		12
#define EACCES		13
#define EFAULT		14
#define ENOTBLK		15
#define EBUSY		16
#define EEXIST		17
#define EXDEV		18
#define ENODEV		19
#define ENOTDIR		20
#define EISDIR		21
#define EINVAL		22
#define ENFILE		23
#define EMFILE		24
#define ENOTTY		25
#define ETXTBSY		26
#define EFBIG		27
#define ENOSPC		28
#define ESPIPE		29
#define EROFS		30
#define EMLINK		31
#define EPIPE		32
#define EDOM		33
#define ERANGE		34
#define EDEADLK		35
#define ENAMETOOLONG	36
#define ENOLCK		37
#define ENOSYS		38
#define ENOTEMPTY	39

#endif
