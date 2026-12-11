/*
 *  linux/fs/exec.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * #!-checking implemented by tytso.
 */

/*
 * Demand-loading implemented 01.12.91 - no need to read anything but
 * the header into memory. The inode of the executable is put into
 * "current->executable", and page faults do the actual loading. Clean.
 *
 * Once more I can proudly say that linux stood up to being changed: it
 * was less than 2 hours work to get demand-loading completely implemented.
 */

/*
 * 程序加载与执行模块（exec）。
 *
 * 本文件实现了对二进制可执行文件和 shell 脚本的加载与执行，核心函数是
 * do_execve()。它是系统调用 int 0x80 中功能号 __NR_execve 对应的 C 处理函数，
 * 也是 exec() 函数族的底层实现。exec() 族的 5 个函数一般在库函数中实现，
 * 最后都要调用这个系统调用。
 *
 * do_execve() 的主要工作：
 *   - 读取并检查可执行文件的文件头，校验文件类型和执行权限；
 *   - 若是 shell 脚本（前两个字节为 "#!"），解析出解释器名字和参数，
 *     再以解释器为目标重新加载；
 *   - 把命令行参数和环境字符串复制到新用户栈的页面中，并建立指针表；
 *   - 释放当前进程旧的页表和内存，设置新的 LDT 段基址/限长；
 *   - 设置 eip 和用户栈指针，返回后由系统调用返回路径开始执行新程序。
 */

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <a.out.h>

#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <asm/segment.h>

extern int sys_exit(int exit_code);
extern int sys_close(int fd);

/*
 * MAX_ARG_PAGES defines the number of pages allocated for arguments
 * and envelope for the new program. 32 should suffice, this gives
 * a maximum env+arg of 128kB !
 */
/*
 * MAX_ARG_PAGES 定义为新程序参数和环境变量分配的页面数。
 * 32 页足够了，这样参数加环境变量最大为 128KB。
 */
#define MAX_ARG_PAGES 32

/*
 * create_tables() parses the env- and arg-strings in new user
 * memory and creates the pointer tables from them, and puts their
 * addresses on the "stack", returning the new stack pointer value.
 */
/**
 * create_tables - 在新用户内存中建立 argv/envp 指针表
 * @p: 字符串区末尾（栈顶）位置
 * @argc: 参数个数
 * @envc: 环境变量个数
 *
 * 解析新用户内存中的参数和环境字符串，从 p 向下为 argv[]/envp[] 及 argc、argv、
 * envp 留出空间并填写各指针，两个指针数组均以 NULL 结尾。
 *
 * Return: 返回新的栈指针值。
 */
static unsigned long * create_tables(char * p,int argc,int envc)
{
	unsigned long *argv,*envp;
	unsigned long * sp;

	sp = (unsigned long *) (0xfffffffc & (unsigned long) p);	/* 栈指针对齐到 4 字节 */
	sp -= envc+1;			/* 为 envp 指针数组（含结尾 NULL）留空间 */
	envp = sp;
	sp -= argc+1;			/* 为 argv 指针数组（含结尾 NULL）留空间 */
	argv = sp;
	put_fs_long((unsigned long)envp,--sp);	/* 压入 envp */
	put_fs_long((unsigned long)argv,--sp);	/* 压入 argv */
	put_fs_long((unsigned long)argc,--sp);	/* 压入 argc */
	while (argc-->0) {
		/* 让 argv[] 中的每项指向对应的参数字符串 */
		put_fs_long((unsigned long) p,argv++);
		while (get_fs_byte(p++)) /* nothing */ ;
	}
	put_fs_long(0,argv);		/* argv 数组以 NULL 结尾 */
	while (envc-->0) {
		/* 让 envp[] 中的每项指向对应的环境字符串 */
		put_fs_long((unsigned long) p,envp++);
		while (get_fs_byte(p++)) /* nothing */ ;
	}
	put_fs_long(0,envp);		/* envp 数组以 NULL 结尾 */
	return sp;
}

/*
 * count() counts the number of arguments/envelopes
 */
/**
 * count - 统计参数或环境变量字符串个数
 * @argv: 用户空间字符串指针数组，以 NULL 结尾
 *
 * 依次读取数组中的指针并计数，直到遇到 NULL 为止。
 *
 * Return: 返回非空指针的个数；argv 为 NULL 时返回 0。
 */
static int count(char ** argv)
{
	int i=0;
	char ** tmp;

	if (tmp = argv)
		while (get_fs_long((unsigned long *) (tmp++)))
			i++;

	return i;
}

/*
 * 'copy_string()' copies argument/envelope strings from user
 * memory to free pages in kernel mem. These are in a format ready
 * to be put directly into the top of new user memory.
 *
 * Modified by TYT, 11/24/91 to add the from_kmem argument, which specifies
 * whether the string and the string array are from user or kernel segments:
 * 
 * from_kmem     argv *        argv **
 *    0          user space    user space
 *    1          kernel space  user space
 *    2          kernel space  kernel space
 * 
 * We do this by playing games with the fs segment register.  Since it
 * it is expensive to load a segment register, we try to avoid calling
 * set_fs() unless we absolutely have to.
 */
/**
 * copy_strings - 把参数/环境字符串复制到内核申请的内存页面
 * @argc: 要复制的字符串个数
 * @argv: 字符串指针数组
 * @page: 保存已申请页面指针的数组
 * @p: 当前栈中可用位置的偏移
 * @from_kmem: 字符串与指针数组所在段，0 均为用户空间、1 字符串在内核空间、
 *             2 两者都在内核空间
 *
 * 从栈顶向下复制字符串，页面不足时用 get_free_page() 申请新页并记入 page[]。
 * 通过切换 fs 段寄存器访问不同段的字符串；由于装入段寄存器代价较高，除非必要
 * 否则避免调用 set_fs()。
 *
 * Return: 返回复制后的新栈顶位置 p；超出预留空间或申请页面失败时返回 0。
 */
static unsigned long copy_strings(int argc,char ** argv,unsigned long *page,
		unsigned long p, int from_kmem)
{
	char *tmp, *pag;
	int len, offset = 0;
	unsigned long old_fs, new_fs;

	if (!p)
		return 0;	/* bullet-proofing */
	new_fs = get_ds();
	old_fs = get_fs();
	if (from_kmem==2)
		set_fs(new_fs);		/* 字符串数组和字符串都在内核空间 */
	while (argc-- > 0) {
		if (from_kmem == 1)
			set_fs(new_fs);	/* 字符串数组在内核空间 */
		if (!(tmp = (char *)get_fs_long(((unsigned long *)argv)+argc)))
			panic("argc is wrong");
		if (from_kmem == 1)
			set_fs(old_fs);
		len=0;		/* remember zero-padding */
		do {
			len++;		/* 计算字符串长度（含结尾的 0） */
		} while (get_fs_byte(tmp++));
		if (p-len < 0) {	/* this shouldn't happen - 128kB */
			/* 参数总长度超出预留空间，正常不应发生 */
			set_fs(old_fs);
			return 0;
		}
		while (len) {
			--p; --tmp; --len;
			if (--offset < 0) {
				/* 当前页面已用完，需要换到下一页 */
				offset = p % PAGE_SIZE;
				if (from_kmem==2)
					set_fs(old_fs);
				if (!(pag = (char *) page[p/PAGE_SIZE]) &&
				    !(pag = (char *) page[p/PAGE_SIZE] =
				      (unsigned long *) get_free_page())) 
					return 0;
				if (from_kmem==2)
					set_fs(new_fs);

			}
			*(pag + offset) = get_fs_byte(tmp);
		}
	}
	if (from_kmem==2)
		set_fs(old_fs);
	return p;
}

/**
 * change_ldt - 修改 LDT 为新程序设置代码段和数据段
 * @text_size: 代码段长度
 * @page: 保存参数页面的数组
 *
 * 按 text_size 向上取整设置代码段限长，数据段最大 64MB，二者共用同一基址；
 * 把 fs 切到新数据段后，从数据段顶端向下把参数页面逐页映射到线性地址空间。
 *
 * Return: 返回数据段限长。
 */
static unsigned long change_ldt(unsigned long text_size,unsigned long * page)
{
	unsigned long code_limit,data_limit,code_base,data_base;
	int i;

	code_limit = text_size+PAGE_SIZE -1;
	code_limit &= 0xFFFFF000;	/* 代码段限长按页向上取整 */
	data_limit = 0x4000000;		/* 数据段最大 64MB */
	code_base = get_base(current->ldt[1]);
	data_base = code_base;		/* 代码段和数据段共用同一基址 */
	set_base(current->ldt[1],code_base);
	set_limit(current->ldt[1],code_limit);
	set_base(current->ldt[2],data_base);
	set_limit(current->ldt[2],data_limit);
/* make sure fs points to the NEW data segment */
/* 确保 fs 段寄存器指向新的数据段 */
	__asm__("pushl $0x17\n\tpop %%fs"::);
	data_base += data_limit;
	for (i=MAX_ARG_PAGES-1 ; i>=0 ; i--) {
		/* 从数据段顶端向下，把参数页面逐页映射到线性地址空间 */
		data_base -= PAGE_SIZE;
		if (page[i])
			put_page(page[i],data_base);
	}
	return data_limit;
}

/*
 * 'do_execve()' executes a new program.
 */
/**
 * do_execve - 执行新程序的核心函数
 * @eip: 系统调用返回时保存的寄存器数组，eip[0] 为入口、eip[3] 为用户栈指针
 * @tmp: 未使用的临时参数
 * @filename: 可执行文件路径名
 * @argv: 参数指针数组
 * @envp: 环境变量指针数组
 *
 * 读取并检查可执行文件头和权限；若以 "#!" 开头则解析出解释器并重新加载。
 * 把参数和环境字符串复制到内核页面，释放旧页表和文件，设置新 LDT、用户栈及
 * 寄存器，返回后由系统调用返回路径开始执行新程序。
 *
 * Return: 成功返回 0；文件、权限或格式错误返回负的错误码。
 */
int do_execve(unsigned long * eip,long tmp,char * filename,
	char ** argv, char ** envp)
{
	struct m_inode * inode;
	struct buffer_head * bh;
	struct exec ex;
	unsigned long page[MAX_ARG_PAGES];
	int i,argc,envc;
	int e_uid, e_gid;
	int retval;
	int sh_bang = 0;
	unsigned long p=PAGE_SIZE*MAX_ARG_PAGES-4;

	if ((0xffff & eip[1]) != 0x000f)
		panic("execve called from supervisor mode");
	for (i=0 ; i<MAX_ARG_PAGES ; i++)	/* clear page-table */
		page[i]=0;			/* 清空参数页面指针表 */
	if (!(inode=namei(filename)))		/* get executables inode */
		return -ENOENT;
	argc = count(argv);
	envc = count(envp);
	
restart_interp:
	if (!S_ISREG(inode->i_mode)) {	/* must be regular file */
		retval = -EACCES;		/* 可执行文件必须是普通文件 */
		goto exec_error2;
	}
	i = inode->i_mode;
	e_uid = (i & S_ISUID) ? inode->i_uid : current->euid;	/* setuid 位决定新进程的有效 uid */
	e_gid = (i & S_ISGID) ? inode->i_gid : current->egid;	/* setgid 位决定新进程的有效 gid */
	if (current->euid == inode->i_uid)
		i >>= 6;
	else if (current->egid == inode->i_gid)
		i >>= 3;
	if (!(i & 1) &&
	    !((inode->i_mode & 0111) && suser())) {
		/* 没有可执行权限，超级用户对带任一执行位的文件例外 */
		retval = -ENOEXEC;
		goto exec_error2;
	}
	if (!(bh = bread(inode->i_dev,inode->i_zone[0]))) {
		retval = -EACCES;
		goto exec_error2;
	}
	ex = *((struct exec *) bh->b_data);	/* read exec-header */
	if ((bh->b_data[0] == '#') && (bh->b_data[1] == '!') && (!sh_bang)) {
		/*
		 * This section does the #! interpretation.
		 * Sorta complicated, but hopefully it will work.  -TYT
		 */
		/*
		 * 这一段处理 "#!" 开头的 shell 脚本。
		 * 有点复杂，但希望它能正常工作。 -TYT
		 */

		char buf[1023], *cp, *interp, *i_name, *i_arg;
		unsigned long old_fs;

		strncpy(buf, bh->b_data+2, 1022);	/* 取出 "#!" 之后的一行 */
		brelse(bh);
		iput(inode);
		buf[1022] = '\0';
		if (cp = strchr(buf, '\n')) {
			*cp = '\0';		/* 截掉行尾换行符 */
			for (cp = buf; (*cp == ' ') || (*cp == '\t'); cp++);
		}
		if (!cp || *cp == '\0') {
			retval = -ENOEXEC; /* No interpreter name found */
			goto exec_error1;	/* 没有找到解释器名字 */
		}
		interp = i_name = cp;
		i_arg = 0;
		for ( ; *cp && (*cp != ' ') && (*cp != '\t'); cp++) {
 			if (*cp == '/')
				i_name = cp+1;	/* i_name 只保留解释器的基本名 */
		}
		if (*cp) {
			*cp++ = '\0';		/* 解释器名字与可选参数分开 */
			i_arg = cp;
		}
		/*
		 * OK, we've parsed out the interpreter name and
		 * (optional) argument.
		 */
		/*
		 * 好了，已经解析出解释器名字和（可选的）参数。
		 */
		if (sh_bang++ == 0) {
			/* 第一次处理脚本时，先复制环境变量和脚本名之后的参数 */
			p = copy_strings(envc, envp, page, p, 0);
			p = copy_strings(--argc, argv+1, page, p, 0);
		}
		/*
		 * Splice in (1) the interpreter's name for argv[0]
		 *           (2) (optional) argument to interpreter
		 *           (3) filename of shell script
		 *
		 * This is done in reverse order, because of how the
		 * user environment and arguments are stored.
		 */
		/*
		 * 依次把 (1) 解释器名字作为 argv[0]、(2) 解释器的可选参数、
		 * (3) shell 脚本文件名拼接到参数区。
		 * 由于用户环境和参数在栈中是从高地址向低地址存放的，
		 * 这里必须按相反的顺序复制。
		 */
		p = copy_strings(1, &filename, page, p, 1);
		argc++;
		if (i_arg) {
			p = copy_strings(1, &i_arg, page, p, 2);
			argc++;
		}
		p = copy_strings(1, &i_name, page, p, 2);
		argc++;
		if (!p) {
			retval = -ENOMEM;
			goto exec_error1;
		}
		/*
		 * OK, now restart the process with the interpreter's inode.
		 */
		/*
		 * 好了，现在用解释器的 i 节点重新开始加载过程。
		 */
		old_fs = get_fs();
		set_fs(get_ds());
		if (!(inode=namei(interp))) { /* get executables inode */
			set_fs(old_fs);
			retval = -ENOENT;
			goto exec_error1;
		}
		set_fs(old_fs);
		goto restart_interp;
	}
	brelse(bh);
	if (N_MAGIC(ex) != ZMAGIC || ex.a_trsize || ex.a_drsize ||
		ex.a_text+ex.a_data+ex.a_bss>0x3000000 ||
		inode->i_size < ex.a_text+ex.a_data+ex.a_syms+N_TXTOFF(ex)) {
		/* 文件头不是 ZMAGIC 格式，或带重定位信息，或代码+数据过大，或文件长度不符 */
		retval = -ENOEXEC;
		goto exec_error2;
	}
	if (N_TXTOFF(ex) != BLOCK_SIZE) {
		/* 代码段必须从文件第一个数据块（1024 字节）之后开始 */
		printk("%s: N_TXTOFF != BLOCK_SIZE. See a.out.h.", filename);
		retval = -ENOEXEC;
		goto exec_error2;
	}
	if (!sh_bang) {
		/* 普通可执行文件：复制全部环境变量和参数 */
		p = copy_strings(envc,envp,page,p,0);
		p = copy_strings(argc,argv,page,p,0);
		if (!p) {
			retval = -ENOMEM;
			goto exec_error2;
		}
	}
/* OK, This is the point of no return */
/* 好，从这里开始就不能再失败返回了，进程将被彻底替换 */
	if (current->executable)
		iput(current->executable);
	current->executable = inode;	/* 记录新程序 i 节点，供按需加载使用 */
	for (i=0 ; i<32 ; i++)
		current->sigaction[i].sa_handler = NULL;	/* 复位所有信号处理函数 */
	for (i=0 ; i<NR_OPEN ; i++)
		if ((current->close_on_exec>>i)&1)
			sys_close(i);		/* 关闭执行时需关闭的文件 */
	current->close_on_exec = 0;
	free_page_tables(get_base(current->ldt[1]),get_limit(0x0f));	/* 释放旧代码段页表 */
	free_page_tables(get_base(current->ldt[2]),get_limit(0x17));	/* 释放旧数据段页表 */
	if (last_task_used_math == current)
		last_task_used_math = NULL;
	current->used_math = 0;
	p += change_ldt(ex.a_text,page)-MAX_ARG_PAGES*PAGE_SIZE;
	p = (unsigned long) create_tables((char *)p,argc,envc);
	current->brk = ex.a_bss +
		(current->end_data = ex.a_data +
		(current->end_code = ex.a_text));	/* 设置代码/数据段末尾和 brk */
	current->start_stack = p & 0xfffff000;
	current->euid = e_uid;
	current->egid = e_gid;
	i = ex.a_text+ex.a_data;
	while (i&0xfff)
		put_fs_byte(0,(char *) (i++));	/* 把代码+数据末尾不足一页的部分清零 */
	eip[0] = ex.a_entry;		/* eip, magic happens :-) */
	eip[3] = p;			/* stack pointer */
	return 0;
exec_error2:
	iput(inode);
exec_error1:
	for (i=0 ; i<MAX_ARG_PAGES ; i++)
		free_page(page[i]);	/* 出错时释放已申请的参数字符串页面 */
	return(retval);
}
