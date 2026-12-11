/*
 * 终端 I/O 接口头文件：含有终端 I/O 接口定义，包括 termio 和 termios 数据结构，
 * 以及一些对通用终端接口进行设置的函数原型。
 * 这些函数用于读取或设置终端的属性、线路控制、波特率，以及读取或设置终端前端进程的组 id。
 * 虽然这是 Linux 早期头文件，但已完全符合 POSIX 标准并作了适当扩展。
 * termio 结构（SYS V 系统定义）用短整数表示模式标志集，termios 结构（POSIX 标准）
 * 用长整数表示，两者基本相同，为兼容起见大多数系统同时支持它们。
 */
#ifndef _TERMIOS_H
#define _TERMIOS_H

#define TTY_BUF_SIZE 1024 // tty 中的缓冲区长度

/* 0x54 只是一个魔数，目的是使这些命令常数相对唯一（0x54 即字符 'T'） */

/* tt y 设备的 ioctl 调用命令集，ioctl 把命令编码在低位字中 */

#define TCGETS		0x5401 // 取终端 termios 结构信息（参见 tcgetattr）
#define TCSETS		0x5402 // 设置终端 termios 结构信息（参见 tcsetattr TCSANOW）
#define TCSETSW		0x5403 // 设置前先等待输出队列数据发送完（参见 TCSADRAIN）
#define TCSETSF		0x5404 // 设置前先等待输出排空并刷新输入队列（参见 TCSAFLUSH）
#define TCGETA		0x5405 // 取终端 termio 结构信息
#define TCSETA		0x5406 // 设置终端 termio 结构信息
#define TCSETAW		0x5407 // 设置 termio 前等待输出排空
#define TCSETAF		0x5408 // 设置 termio 前等待输出排空并刷新输入
#define TCSBRK		0x5409 // 等待输出队列处理完毕；参数为 0 则发送 break（参见 tcsendbreak/tcdrain）
#define TCXONC		0x540A // 开始/停止控制：0 挂起输出，1 恢复输出，2 挂起输入，3 恢复输入（参见 tcflow）
#define TCFLSH		0x540B // 刷新队列：0 刷新输入，1 刷新输出，2 刷新输入输出（参见 tcflush）
#define TIOCEXCL	0x540C // 设置终端独占模式
#define TIOCNXCL	0x540D // 复位终端独占模式
#define TIOCSCTTY	0x540E // 设置 tty 为控制终端
#define TIOCGPGRP	0x540F // 取终端设备进程的组 id（参见 tcgetpgrp）
#define TIOCSPGRP	0x5410 // 设置终端设备进程的组 id（参见 tcsetpgrp）
#define TIOCOUTQ	0x5411 // 取输出队列中的字节数
#define TIOCSTI		0x5412 // 模拟终端输入字符
#define TIOCGWINSZ	0x5413 // 取终端窗口大小
#define TIOCSWINSZ	0x5414 // 设置终端窗口大小
#define TIOCMGET	0x5415 // 取调制解调器线路状态
#define TIOCMBIS	0x5416 // 置位调制解调器线路
#define TIOCMBIC	0x5417 // 清除调制解调器线路
#define TIOCMSET	0x5418 // 设置调制解调器线路
#define TIOCGSOFTCAR	0x5419 // 取软载波检测标志
#define TIOCSSOFTCAR	0x541A // 设置软载波检测标志
#define TIOCINQ		0x541B // 取输入队列中的字节数

struct winsize {
	unsigned short ws_row;
	unsigned short ws_col;
	unsigned short ws_xpixel;
	unsigned short ws_ypixel;
};

#define NCC 8 // termio 结构中控制字符数组大小
/* termio 结构（SYS V 风格，模式标志为短整数） */
struct termio {
	unsigned short c_iflag;		/* input mode flags */
	unsigned short c_oflag;		/* output mode flags */
	unsigned short c_cflag;		/* control mode flags */
	unsigned short c_lflag;		/* local mode flags */
	unsigned char c_line;		/* line discipline */
	unsigned char c_cc[NCC];	/* control characters */
};

#define NCCS 17 // termios 结构中控制字符数组大小
/* termios 结构（POSIX 标准，模式标志为长整数） */
struct termios {
	unsigned long c_iflag;		/* input mode flags */
	unsigned long c_oflag;		/* output mode flags */
	unsigned long c_cflag;		/* control mode flags */
	unsigned long c_lflag;		/* local mode flags */
	unsigned char c_line;		/* line discipline */
	unsigned char c_cc[NCCS];	/* control characters */
};

/* c_cc：控制字符在数组中的下标定义 */
#define VINTR 0 // 中断字符（INTR）
#define VQUIT 1 // 退出字符（QUIT）
#define VERASE 2 // 擦除字符（ERASE）
#define VKILL 3 // 删除行字符（KILL）
#define VEOF 4 // 文件结束字符（EOF）
#define VTIME 5 // 非规范模式的读超时
#define VMIN 6 // 非规范模式的最小读取字符数
#define VSWTC 7 // 切换字符
#define VSTART 8 // 启动字符（START）
#define VSTOP 9 // 停止字符（STOP）
#define VSUSP 10 // 挂起字符（SUSP）
#define VEOL 11 // 行结束字符（EOL）
#define VREPRINT 12 // 重新显示字符
#define VDISCARD 13 // 丢弃输出字符
#define VWERASE 14 // 删除单词字符
#define VLNEXT 15 // 引用下一个字符
#define VEOL2 16 // 第二个行结束字符

/* c_iflag：输入模式标志位 */
#define IGNBRK	0000001 // 忽略 break 条件
#define BRKINT	0000002 // break 时产生中断信号
#define IGNPAR	0000004 // 忽略奇偶校验错
#define PARMRK	0000010 // 标记奇偶校验错
#define INPCK	0000020 // 使能输入奇偶校验
#define ISTRIP	0000040 // 剥离输入字节高位
#define INLCR	0000100 // 把输入 NL 转换为 CR
#define IGNCR	0000200 // 忽略输入 CR
#define ICRNL	0000400 // 把输入 CR 转换为 NL
#define IUCLC	0001000 // 把输入大写转换为小写
#define IXON	0002000 // 使能输出软件流控（XON/XOFF）
#define IXANY	0004000 // 任意字符均可重新启动输出
#define IXOFF	0010000 // 使能输入软件流控
#define IMAXBEL	0020000 // 输入队列满时响铃

/* c_oflag：输出模式标志位 */
#define OPOST	0000001 // 使能输出后处理
#define OLCUC	0000002 // 把输出小写转换为大写
#define ONLCR	0000004 // 把输出 NL 转换为 CR-NL
#define OCRNL	0000010 // 把输出 CR 转换为 NL
#define ONOCR	0000020 // 第 0 列不输出 CR
#define ONLRET	0000040 // NL 兼有 CR 功能
#define OFILL	0000100 // 使用填充字符代替定时延迟
#define OFDEL	0000200 // 填充字符为 DEL 而不是 NUL
#define NLDLY	0000400 // 换行延迟屏蔽码
#define   NL0	0000000
#define   NL1	0000400
#define CRDLY	0003000 // 回车延迟屏蔽码
#define   CR0	0000000
#define   CR1	0001000
#define   CR2	0002000
#define   CR3	0003000
#define TABDLY	0014000 // 制表符延迟屏蔽码
#define   TAB0	0000000
#define   TAB1	0004000
#define   TAB2	0010000
#define   TAB3	0014000
#define   XTABS	0014000
#define BSDLY	0020000 // 退格延迟屏蔽码
#define   BS0	0000000
#define   BS1	0020000
#define VTDLY	0040000 // 垂直制表延迟屏蔽码
#define   VT0	0000000
#define   VT1	0040000
#define FFDLY	0040000 // 换页延迟屏蔽码
#define   FF0	0000000
#define   FF1	0040000

/* c_cflag：控制模式标志位含义（波特率、字符长度、停止位等） */
#define CBAUD	0000017
#define  B0	0000000		/* hang up */
#define  B50	0000001
#define  B75	0000002
#define  B110	0000003
#define  B134	0000004
#define  B150	0000005
#define  B200	0000006
#define  B300	0000007
#define  B600	0000010
#define  B1200	0000011
#define  B1800	0000012
#define  B2400	0000013
#define  B4800	0000014
#define  B9600	0000015
#define  B19200	0000016
#define  B38400	0000017
#define EXTA B19200
#define EXTB B38400
#define CSIZE	0000060
#define   CS5	0000000
#define   CS6	0000020
#define   CS7	0000040
#define   CS8	0000060
#define CSTOPB	0000100
#define CREAD	0000200
#define CPARENB	0000400
#define CPARODD	0001000
#define HUPCL	0002000
#define CLOCAL	0004000
#define CIBAUD	03600000		/* input baud rate (not used) */
#define CRTSCTS	020000000000		/* flow control */

#define PARENB CPARENB
#define PARODD CPARODD

/* c_lflag：本地模式标志位 */
#define ISIG	0000001 // 使能信号字符处理
#define ICANON	0000002 // 使能规范输入模式
#define XCASE	0000004 // 规范化大小写转换
#define ECHO	0000010 // 使能输入回显
#define ECHOE	0000020 // 擦除字符时回显退格
#define ECHOK	0000040 // KILL 字符后回显换行
#define ECHONL	0000100 // 即使不回显也回显换行
#define NOFLSH	0000200 // 产生中断信号时不刷新队列
#define TOSTOP	0000400 // 后台进程写终端时发 SIGTTOU
#define ECHOCTL	0001000 // 以 ^X 形式回显控制字符
#define ECHOPRT	0002000 // 以可见形式回显擦除字符
#define ECHOKE	0004000 // KILL 时逐字符回显擦除
#define FLUSHO	0010000 // 刷新输出
#define PENDIN	0040000 // 有未处理的输入字符待重新显示
#define IEXTEN	0100000 // 使能扩展输入处理

/* modem 线路状态位 */
#define TIOCM_LE	0x001 // 线路使能
#define TIOCM_DTR	0x002 // 数据终端就绪
#define TIOCM_RTS	0x004 // 请求发送
#define TIOCM_ST	0x008 // 次级发送
#define TIOCM_SR	0x010 // 次级接收
#define TIOCM_CTS	0x020 // 清除发送
#define TIOCM_CAR	0x040 // 载波检测
#define TIOCM_RNG	0x080 // 振铃指示
#define TIOCM_DSR	0x100 // 数据设备就绪
#define TIOCM_CD	TIOCM_CAR
#define TIOCM_RI	TIOCM_RNG

/* tcflow() 和 TCXONC 使用的流控动作 */
#define	TCOOFF		0
#define	TCOON		1
#define	TCIOFF		2
#define	TCION		3

/* tcflush() 和 TCFLSH 使用的队列选择参数 */
#define	TCIFLUSH	0
#define	TCOFLUSH	1
#define	TCIOFLUSH	2

/* tcsetattr() 使用的设置时机参数 */
#define	TCSANOW		0
#define	TCSADRAIN	1
#define	TCSAFLUSH	2

typedef int speed_t;

extern speed_t cfgetispeed(struct termios *termios_p); // 取输入波特率
extern speed_t cfgetospeed(struct termios *termios_p); // 取输出波特率
extern int cfsetispeed(struct termios *termios_p, speed_t speed); // 设置输入波特率
extern int cfsetospeed(struct termios *termios_p, speed_t speed); // 设置输出波特率
extern int tcdrain(int fildes); // 等待输出队列中的数据全部发送完
extern int tcflow(int fildes, int action); // 控制终端的流控（挂起/恢复输入输出）
extern int tcflush(int fildes, int queue_selector); // 刷新（清空）未传送或未读取的数据队列
extern int tcgetattr(int fildes, struct termios *termios_p); // 读取终端的 termios 属性
extern int tcsendbreak(int fildes, int duration); // 发送 break 信号
extern int tcsetattr(int fildes, int optional_actions, // 设置终端属性，optional_actions 为 TCSANOW/TCSADRAIN/TCSAFLUSH
	struct termios *termios_p);

#endif
