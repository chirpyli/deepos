/*
 *  linux/init/main.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * Linux 0.11 内核初始化的 C 语言入口。
 * head.s 通过 ret 跳到 main() 后，这里依次完成内存管理、陷阱处理、
 * 设备、时钟、调度、缓冲区以及硬盘/软盘初始化，最后进入用户态并创建 init 进程。
 */

#define __LIBRARY__		/* 让 unistd.h 暴露库函数和系统调用相关声明 */
#include <unistd.h>
#include <time.h>

/*
 * we need this inline - forking from kernel space will result
 * in NO COPY ON WRITE (!!!), until an execve is executed. This
 * is no problem, but for the stack. This is handled by not letting
 * main() use the stack at all after fork(). Thus, no function
 * calls - which means inline code for fork too, as otherwise we
 * would use the stack upon exit from 'fork()'.
 *
 * Actually only pause and fork are needed inline, so that there
 * won't be any messing with the stack from main(), but we define
 * some others too.
 */

/**
 * fork - 从内核空间创建子进程
 *
 * 必须内联：从 kernel space 发起 fork() 时，execve() 前不会产生 Copy on Write（写时复制）。
 * 系统调用使用 kernel stack，不会影响 user stack；但 fork() 后 main() 不能再使用 user stack，
 * 因此 fork 使用 inline code，避免从 fork() 返回时使用 stack。
 *
 * Return: 父进程返回子进程 pid，子进程返回 0；失败置 errno 并返回 -1。
 */

static inline _syscall0(int,fork)		/* fork 必须内联，避免 fork 后使用用户栈 */
/**
 * pause - 等待信号并让出 CPU
 *
 * 与 fork 一样必须内联：实际上只有 pause 和 fork 必须 inline，
 * 这样才能避免 main() 在任务 0 的空闲循环中使用 user stack。
 *
 * Return: 收到信号并处理完成后返回 -1 并设置 errno 为 EINTR。
 */
static inline _syscall0(int,pause)		/* pause 也必须内联，避免任务0使用用户栈 */
/**
 * setup - 读取硬盘参数并安装根文件系统
 *
 * 作为其他内联系统调用之一定义，同样遵循 fork() 后 main() 不再使用 user stack 的约束。
 *
 * Return: 成功返回 0；失败置 errno 并返回 -1。
 */
static inline _syscall1(int,setup,void *,BIOS)	/* setup：读取硬盘参数并安装根文件系统 */
/**
 * sync - 同步文件系统缓冲区
 *
 * 与 fork、pause 一样以内联方式定义，避免在 main() 的任务 0 空闲路径中使用 user stack。
 *
 * Return: 成功返回 0；失败置 errno 并返回 -1。
 */
static inline _syscall0(int,sync)		/* sync：同步文件系统缓冲区 */

#include <linux/tty.h>
#include <linux/sched.h>
#include <linux/head.h>
#include <asm/system.h>
#include <asm/io.h>

#include <stddef.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>

#include <linux/fs.h>

static char printbuf[1024];	/* 内核初始化阶段使用的格式化输出缓冲区 */

/* 下列函数分别由 mm、kernel、fs、lib 等模块提供，main() 按顺序调用它们完成初始化 */
extern int vsprintf();
extern void init(void);
extern void blk_dev_init(void);
extern void chr_dev_init(void);
extern void hd_init(void);
extern void floppy_init(void);
extern void mem_init(long start, long end);
extern long rd_init(long mem_start, int length);
extern long kernel_mktime(struct tm * tm);
extern long startup_time;

/*
 * This is set up by the setup-routine at boot-time
 *
 * 这些地址由 setup.s 在实模式下从 BIOS 收集并保存；
 * main() 进入保护模式后从这里读取启动参数。
 */
#define EXT_MEM_K (*(unsigned short *)0x90002)		/* 1MB 以上的扩展内存大小，单位 KB */
#define DRIVE_INFO (*(struct drive_info *)0x90080)	/* 0x90080 起的两块硬盘参数表 */
#define ORIG_ROOT_DEV (*(unsigned short *)0x901FC)	/* 启动时写入的根设备号 */

/*
 * Yeah, yeah, it's ugly, but I cannot find how to do this correctly
 * and this seems to work. I anybody has more info on the real-time
 * clock I'd be interested. Most of this was trial and error, and some
 * bios-listing reading. Urghh.
 *
 * 中文说明：CMOS 的访问方式很原始——先向端口 0x70 写入寄存器索引，
 * 再从端口 0x71 读取对应字节。这里的 0x80|addr 是当年的历史写法。
 */

#define CMOS_READ(addr) ({ \
outb_p(0x80|addr,0x70); \
inb_p(0x71); \
})

#define BCD_TO_BIN(val) ((val)=((val)&15) + ((val)>>4)*10) /* BCD 码转二进制 */

/**
 * time_init - 从 CMOS RTC 读取启动时间
 *
 * 读取 CMOS 中的秒、分、时、日、月、年，重复读取秒值直到稳定，
 * 再把 BCD 码转换为二进制，并把月份从 1~12 调整为 0~11。
 * 最后通过 kernel_mktime() 计算开机时间 startup_time。
 */
static void time_init(void)
{
	struct tm time;			/* struct tm 定义在 include/time.h 中 */

	do {
		time.tm_sec = CMOS_READ(0);	/* 当前秒 */
		time.tm_min = CMOS_READ(2);	/* 当前分 */
		time.tm_hour = CMOS_READ(4);	/* 当前时 */
		time.tm_mday = CMOS_READ(7);	/* 一月中的第几天 */
		time.tm_mon = CMOS_READ(8);	/* 当前月份（1~12） */
		time.tm_year = CMOS_READ(9);	/* 当前年份 */
	} while (time.tm_sec != CMOS_READ(0));	/* 重读直到秒值稳定，避免跨秒读到不一致时间 */
	BCD_TO_BIN(time.tm_sec);		/* 以下均把 BCD 码转换为二进制 */
	BCD_TO_BIN(time.tm_min);
	BCD_TO_BIN(time.tm_hour);
	BCD_TO_BIN(time.tm_mday);
	BCD_TO_BIN(time.tm_mon);
	BCD_TO_BIN(time.tm_year);
	time.tm_mon--;				/* CMOS 月份为 1~12，tm_mon 范围为 0~11 */
	startup_time = kernel_mktime(&time);	/* 转换为 Unix 时间戳（秒） */
}

static long memory_end = 0;		/* 机器物理内存末尾地址（字节） */
static long buffer_memory_end = 0;	/* 高速缓冲区末端地址 */
static long main_memory_start = 0;	/* 主内存区（用于分页管理）起始地址 */

struct drive_info { char dummy[32]; } drive_info;	/* 启动时从 0x90080 复制的硬盘参数表 */

/**
 * main - 内核初始化的 C 语言入口
 *
 * head.s 通过 ret 跳到这里，此时中断仍被禁止；完成必要的初始化后再开中断。
 * 依次初始化内存管理、陷阱、设备、时钟、调度、缓冲区以及硬盘/软盘，
 * 最后切到用户态并 fork 出 init 进程；随后以任务 0（idle/空闲任务）身份在空闲循环中调用 pause()。
 */
void main(void)		/* This really IS void, no error here. */
{			/* The startup routine assumes (well, ...) this */
/*
 * Interrupts are still disabled. Do necessary setups, then
 * enable them
 *
 * 此时中断仍被禁止；完成必要的初始化后再执行 sti() 开中断。
 */
	ROOT_DEV = ORIG_ROOT_DEV;	/* 取 setup.s 保存的根设备号 */
	drive_info = DRIVE_INFO;	/* 复制启动时保存的硬盘参数表 */
	memory_end = (1<<20) + (EXT_MEM_K<<10);	/* 1MB + 扩展内存（KB 转字节） */
	memory_end &= 0xfffff000;		/* 按 4KB 页边界向下对齐 */
	if (memory_end > 16*1024*1024)		/* Linux 0.11 只管理前 16MB */
		memory_end = 16*1024*1024;
	if (memory_end > 12*1024*1024)		/* 大于 12MB：缓冲区末端设为 4MB */
		buffer_memory_end = 4*1024*1024;
	else if (memory_end > 6*1024*1024)	/* 大于 6MB：缓冲区末端设为 2MB */
		buffer_memory_end = 2*1024*1024;
	else					/* 否则缓冲区末端设为 1MB */
		buffer_memory_end = 1*1024*1024;
	main_memory_start = buffer_memory_end;	/* 主内存从缓冲区末端之后开始 */
#ifdef RAMDISK
	main_memory_start += rd_init(main_memory_start, RAMDISK*1024);	/* 若启用 RAMDISK，先划出内存盘 */
#endif
	mem_init(main_memory_start,memory_end);	/* 内存管理初始化 */
	trap_init();				/* 陷阱门/异常入口初始化 */
	blk_dev_init();				/* 块设备初始化 */
	chr_dev_init();				/* 字符设备初始化 */
	tty_init();				/* tty/终端初始化 */
	time_init();				/* 从 CMOS 读取开机时间 */
	sched_init();				/* 进程调度初始化，建立任务 0 的 TSS/LDT */
	buffer_init(buffer_memory_end);		/* 缓冲区管理初始化 */
	hd_init();				/* 硬盘初始化 */
	floppy_init();				/* 软盘初始化 */
	sti();					/* 所有初始化完成，开中断 */
	move_to_user_mode();			/* 通过 iret 构造用户态返回现场，切到用户态 */
	if (!fork()) {				/* 子进程（任务1/init）返回 0，进入 init() */
		init();
	}
/*
 *   NOTE!!   For any other task 'pause()' would mean we have to get a
 * signal to awaken, but task0 is the sole exception (see 'schedule()')
 * as task 0 gets activated at every idle moment (when no other tasks
 * can run). For task0 'pause()' just means we go check if some other
 * task can run, and if not we return here.
 *
 * 任务0没有其他任务可运行时会被调度器反复激活，因此对任务0来说
 * pause() 只是“去检查有没有其他任务可运行”，没有任务时再回到这里。
 */
	for(;;) pause();
}

/**
 * printf - 内核初始化阶段的格式化输出
 * @fmt: 格式化字符串
 * @...: 可变参数列表
 *
 * 先通过 vsprintf() 写入 printbuf，再用 write(1) 输出到控制台（fd 1）。
 *
 * Return: 返回写入 printbuf 的字节数。
 */
static int printf(const char *fmt, ...)
{
	va_list args;
	int i;

	va_start(args, fmt);
	write(1,printbuf,i=vsprintf(printbuf, fmt, args));	/* fd 1 = stdout（控制台） */
	va_end(args);
	return i;
}

/* 执行 /etc/rc 时使用的 shell 参数和环境变量 */
static char * argv_rc[] = { "/bin/sh", NULL };
static char * envp_rc[] = { "HOME=/", NULL };

/* 登录 shell 使用的参数：argv[0] 以 '-' 开头，表示登录 shell */
static char * argv[] = { "-/bin/sh",NULL };
static char * envp[] = { "HOME=/usr/root", NULL };

/**
 * init - 任务 1 的用户态初始化进程
 *
 * 由 main() fork 出的子进程进入这里：安装根文件系统，建立控制台标准输入输出，
 * 启动 /etc/rc 并等待其结束，然后循环创建登录 shell 并等待其退出，
 * 期间输出退出码并同步文件系统缓冲区。
 */
void init(void)
{
	int pid,i;

	setup((void *) &drive_info);	/* 系统调用：读取硬盘分区表、加载 RAMDISK 并安装根文件系统 */
	(void) open("/dev/tty0",O_RDWR,0);	/* 首次打开文件得到 fd0（stdin） */
	(void) dup(0);				/* 复制 fd0 → fd1（stdout） */
	(void) dup(0);				/* 复制 fd0 → fd2（stderr） */
	printf("%d buffers = %d bytes buffer space\n\r",NR_BUFFERS,
		NR_BUFFERS*BLOCK_SIZE);			/* 输出缓冲区数量和总字节数 */
	printf("Free mem: %d bytes\n\r",memory_end-main_memory_start);	/* 输出主内存空闲字节数 */
	if (!(pid=fork())) {			/* 子进程：创建任务2，执行 /etc/rc */
		close(0);			/* 关闭继承的 stdin */
		if (open("/etc/rc",O_RDONLY,0))	/* 把 /etc/rc 作为 stdin，打开失败则退出 */
			_exit(1);
		execve("/bin/sh",argv_rc,envp_rc);	/* 用 sh 读取 /etc/rc 中的命令 */
		_exit(2);			/* execve 失败则退出 */
	}
	if (pid>0)
		while (pid != wait(&i))		/* 父进程等待 /etc/rc 子进程结束 */
			/* nothing */;
	while (1) {				/* 持续创建登录 shell */
		if ((pid=fork())<0) {
			printf("Fork failed in init\r\n");
			continue;
		}
		if (!pid) {			/* 子进程：建立新会话并启动登录 shell */
			close(0);close(1);close(2);	/* 关闭继承的标准 fd */
			setsid();			/* 创建新会话，成为会话首进程 */
			(void) open("/dev/tty0",O_RDWR,0);	/* 重新打开控制台作为 stdin */
			(void) dup(0);			/* fd1 = stdout */
			(void) dup(0);			/* fd2 = stderr */
			_exit(execve("/bin/sh",argv,envp));	/* 执行登录 shell */
		}
		while (1)
			if (pid == wait(&i))		/* 等待登录 shell 结束 */
				break;
		printf("\n\rchild %d died with code %04x\n\r",pid,i);	/* 输出退出码 */
		sync();				/* 同步文件系统缓冲区 */
	}
	_exit(0);	/* NOTE! _exit, not exit()；_exit 直接执行 sys_exit，不做 stdio 清理 */
}
