/*
 *  linux/mm/memory.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * Linux 0.11 内存管理核心：
 * - mem_map[]：每个物理页对应一个字节，记录占用/引用次数；
 * - 页目录和页表：把线性地址映射到物理页；
 * - do_no_page()：缺页时按需分配页面或从可执行文件加载；
 * - do_wp_page()/un_wp_page()：写保护异常时复制页面，实现写时复制；
 * - copy_page_tables()：fork 时共享页表，避免复制整块内存。
 */

/*
 * demand-loading started 01.12.91 - seems it is high on the list of
 * things wanted, and it should be easy to implement. - Linus
 */

/*
 * demand-loading 始于 01.12.91 —— 看起来它在待办事项清单上排得很靠前，
 * 而且实现起来应该不难。 - Linus
 */


/*
 * Ok, demand-loading was easy, shared pages a little bit tricker. Shared
 * pages started 02.12.91, seems to work. - Linus.
 *
 * Tested sharing by executing about 30 /bin/sh: under the old kernel it
 * would have taken more than the 6M I have free, but it worked well as
 * far as I could see.
 *
 * Also corrected some "invalidate()"s - I wasn't doing enough of them.
 */


/*
 * 好吧，demand-loading 确实简单，shared pages 则要棘手一点。shared pages
 * 始于 02.12.91，看起来可以工作。 - Linus。
 *
 * 通过执行大约 30 个 /bin/sh 测试了共享：在旧内核下这会占用超过
 * 我空闲的 6M 内存，但就我观察到的而言，它运行良好。
 *
 * 还修正了一些 "invalidate()" —— 之前我做得不够。
 */


#include <signal.h>

#include <asm/system.h>

#include <linux/sched.h>
#include <linux/head.h>
#include <linux/kernel.h>

volatile void do_exit(long code);

/**
 * oom - 处理内存耗尽
 *
 * 打印错误信息并调用 do_exit(SIGSEGV) 终止当前进程；
 * 这里用 SIGSEGV 作为退出码，表示进程因地址空间/内存问题终止。
 */
static inline volatile void oom(void)
{
	printk("out of memory\n\r");
	do_exit(SIGSEGV);
}

/*
 * 刷新页变换高速缓存（TLB）：重新加载 CR3 即可让 CPU 丢弃旧的页表缓存。
 * Linux 0.11 的页目录固定在物理地址 0，所以这里把 0 装入 CR3。
 */
#define invalidate() \
__asm__("movl %%eax,%%cr3"::"a" (0))

/*
 * 下面这些常量与 head.s 建立的页目录/页表布局紧密相关，不能随意修改。
 * LOW_MEM 以下（1MB 以内）留给内核、缓冲区和显存，不参与页分配。
 */
/* these are not to be changed without changing head.s etc */
#define LOW_MEM 0x100000			/* 低端 1MB：内核、缓冲区和显存使用 */
#define PAGING_MEMORY (15*1024*1024)		/* 可分页的主内存区最大为 15MB */
#define PAGING_PAGES (PAGING_MEMORY>>12)	/* 15MB / 4KB = 3840 个物理页 */
#define MAP_NR(addr) (((addr)-LOW_MEM)>>12)	/* 物理地址转换为 mem_map[] 下标 */
#define USED 100				/* 页面被占用的标记值 */

#define CODE_SPACE(addr) ((((addr)+4095)&~4095) < \
current->start_code + current->end_code)	/* 判断地址是否落在进程代码段 */

static long HIGH_MEMORY = 0;			/* 实际物理内存最高端地址 */

#define copy_page(from,to) \
__asm__("cld ; rep ; movsl"::"S" (from),"D" (to),"c" (1024):"cx","di","si")	/* 复制 4KB 页面 */

/*
 * mem_map[] 是物理页的引用计数/占用表：
 * 0 表示空闲，非 0 表示已占用；值大于 1 通常表示多个进程共享该页。
 */
static unsigned char mem_map [ PAGING_PAGES ] = {0,};

/*
 * Get physical address of first (actually last :-) free page, and mark it
 * used. If no free pages left, return 0.
 */
/**
 * get_free_page - 从主内存区分配一个空闲物理页
 *
 * 从 mem_map[] 末尾向前扫描，找到值为 0 的字节后标记为 1，
 * 计算物理地址并清零整个 4KB 页面。这里只分配物理页，不建立线性地址映射。
 *
 * Return: 成功返回空闲物理页地址；没有空闲页时返回 0。
 */
unsigned long get_free_page(void)
{
register unsigned long __res asm("ax");

__asm__("std ; repne ; scasb\n\t"
	"jne 1f\n\t"
	"movb $1,1(%%edi)\n\t"
	"sall $12,%%ecx\n\t"
	"addl %2,%%ecx\n\t"
	"movl %%ecx,%%edx\n\t"
	"movl $1024,%%ecx\n\t"
	"leal 4092(%%edx),%%edi\n\t"
	"rep ; stosl\n\t"
	"movl %%edx,%%eax\n"
	"1:"
	:"=a" (__res)
	:"0" (0),"i" (LOW_MEM),"c" (PAGING_PAGES),
	"D" (mem_map+PAGING_PAGES-1)
	:"di","cx","dx");
return __res;
}

/*
 * Free a page of memory at physical address 'addr'. Used by
 * 'free_page_tables()'
 */
/**
 * free_page - 释放物理地址 addr 处的一个页面
 * @addr: 要释放页面的物理地址
 *
 * 减少 mem_map[] 中对应页面的引用计数。LOW_MEM 以下属于内核/缓冲区，直接返回；
 * 地址越界或重复释放会触发 panic。
 */
void free_page(unsigned long addr)
{
	if (addr < LOW_MEM) return;
	if (addr >= HIGH_MEMORY)
		panic("trying to free nonexistent page");
	addr -= LOW_MEM;
	addr >>= 12;
	if (mem_map[addr]--) return;
	mem_map[addr]=0;
	panic("trying to free free page");
}

/*
 * This function frees a continuos block of page tables, as needed
 * by 'exit()'. As does copy_page_tables(), this handles only 4Mb blocks.
 */
/**
 * free_page_tables - 释放一段连续的页表
 * @from: 待释放范围的起始线性地址，必须按 4MB 对齐
 * @size: 待释放范围长度，按 4MB 向上取整
 *
 * 供 exit() 使用，与 copy_page_tables() 一样只处理 4MB 对齐的块。
 * 逐个释放页表项指向的物理页，再释放页表本身，并在结束时刷新 TLB。
 *
 * Return: 总是返回 0。
 */
int free_page_tables(unsigned long from,unsigned long size)
{
	unsigned long *pg_table;
	unsigned long * dir, nr;

	if (from & 0x3fffff)
		panic("free_page_tables called with wrong alignment");
	if (!from)
		panic("Trying to free up swapper memory space");
	size = (size + 0x3fffff) >> 22;	/* 长度向上取整为 4MB 页目录项数 */
	dir = (unsigned long *) ((from>>20) & 0xffc); /* _pg_dir = 0 */
	for ( ; size-->0 ; dir++) {
		if (!(1 & *dir))
			continue;
		pg_table = (unsigned long *) (0xfffff000 & *dir);
		for (nr=0 ; nr<1024 ; nr++) {
			if (1 & *pg_table)
				free_page(0xfffff000 & *pg_table);
			*pg_table = 0;
			pg_table++;
		}
		free_page(0xfffff000 & *dir);
		*dir = 0;
	}
	invalidate();
	return 0;
}

/*
 *  Well, here is one of the most complicated functions in mm. It
 * copies a range of linerar addresses by copying only the pages.
 * Let's hope this is bug-free, 'cause this one I don't want to debug :-)
 *
 * Note! We don't copy just any chunks of memory - addresses have to
 * be divisible by 4Mb (one page-directory entry), as this makes the
 * function easier. It's used only by fork anyway.
 *
 * NOTE 2!! When from==0 we are copying kernel space for the first
 * fork(). Then we DONT want to copy a full page-directory entry, as
 * that would lead to some serious memory waste - we just copy the
 * first 160 pages - 640kB. Even that is more than we need, but it
 * doesn't take any more memory - we don't copy-on-write in the low
 * 1 Mb-range, so the pages can be shared with the kernel. Thus the
 * special case for nr=xxxx.
 */
/**
 * copy_page_tables - 复制页目录/页表以支持 fork 时共享物理页面
 * @from: 源线性地址，必须按 4MB 对齐
 * @to: 目标线性地址，必须按 4MB 对齐
 * @size: 复制范围长度，按 4MB 向上取整
 *
 * 复制页表项并把可写页改为只读，后续写访问由 do_wp_page() 触发写时复制（COW）。
 * from==0 表示第一次 fork 复制内核空间，只复制前 160 页（640KB）；低 1MB 页面
 * 不参与写时复制，直接与内核共享。
 *
 * Return: 成功返回 0；分配页表失败时返回 -1。
 */
int copy_page_tables(unsigned long from,unsigned long to,long size)
{
	unsigned long * from_page_table;
	unsigned long * to_page_table;
	unsigned long this_page;
	unsigned long * from_dir, * to_dir;
	unsigned long nr;

	if ((from&0x3fffff) || (to&0x3fffff))
		panic("copy_page_tables called with wrong alignment");
	from_dir = (unsigned long *) ((from>>20) & 0xffc); /* _pg_dir = 0 */
	to_dir = (unsigned long *) ((to>>20) & 0xffc);
	size = ((unsigned) (size+0x3fffff)) >> 22;
	for( ; size-->0 ; from_dir++,to_dir++) {
		if (1 & *to_dir)
			panic("copy_page_tables: already exist");
		if (!(1 & *from_dir))
			continue;
		from_page_table = (unsigned long *) (0xfffff000 & *from_dir);
		if (!(to_page_table = (unsigned long *) get_free_page()))
			return -1;	/* Out of memory, see freeing */
		*to_dir = ((unsigned long) to_page_table) | 7;
		nr = (from==0)?0xA0:1024;	/* 内核空间首次 fork 只复制 160 页=640KB */
		for ( ; nr-- > 0 ; from_page_table++,to_page_table++) {
			this_page = *from_page_table;
			if (!(1 & this_page))
				continue;
			this_page &= ~2;	/* 清 R/W 位，为写时复制做准备 */
			*to_page_table = this_page;
			if (this_page > LOW_MEM) {
				*from_page_table = this_page;
				this_page -= LOW_MEM;
				this_page >>= 12;
				mem_map[this_page]++;
			}
		}
	}
	invalidate();
	return 0;
}

/*
 * This function puts a page in memory at the wanted address.
 * It returns the physical address of the page gotten, 0 if
 * out of memory (either when trying to access page-table or
 * page.)
 */
/**
 * put_page - 把物理页映射到指定的线性地址
 * @page: 要映射的物理页地址
 * @address: 目标线性地址
 *
 * 必要时为 address 分配页表，并写入 P/R/W/U/S 标志（7）；越界或 mem_map[] 不一致时会打印警告。
 * 函数依赖页目录 _pg_dir 位于物理地址 0 且低端内存恒等映射。
 *
 * Return: 成功返回已建立映射的物理页地址；分配页表失败时返回 0。
 */
unsigned long put_page(unsigned long page,unsigned long address) // 把物理页 page 映射到线性地址 address，成功时返回物理页地址
{ // 函数体开始
	unsigned long tmp, *page_table; // tmp 保存新分配页表的物理地址；page_table 用于访问页目录项或页表项

/* NOTE !!! This uses the fact that _pg_dir=0 */ // 中文：注意，下面直接用线性地址访问页目录，依赖页目录 _pg_dir 位于物理地址 0 且低端内存恒等映射

	if (page < LOW_MEM || page >= HIGH_MEMORY) // 若物理页地址小于 1MB 或超过实际物理内存范围，则属于可疑地址
		printk("Trying to put page %p at %p\n",page,address); // 打印警告：尝试把异常物理页 page 映射到线性地址 address
	if (mem_map[(page-LOW_MEM)>>12] != 1) // 检查该物理页在 mem_map[] 中的引用计数是否为 1
		printk("mem_map disagrees with %p at %p\n",page,address); // 打印警告：物理页账本 mem_map[] 与传入物理页状态不一致
	page_table = (unsigned long *) ((address>>20) & 0xffc); // 根据线性地址 address 计算页目录项地址；低 2 位清零是因为每个页目录项占 4 字节
	if ((*page_table)&1) // 测试页目录项的 P 位，为 1 表示该线性地址区间对应的页表已经存在
		page_table = (unsigned long *) (0xfffff000 & *page_table); // 清掉页目录项低 12 位属性位，得到页表物理基址
	else { // 页表不存在时，需要新分配一页作为页表
		if (!(tmp=get_free_page())) // 申请一页空闲物理页作为新页表；返回 0 表示内存不足
			return 0; // 无法分配页表，映射失败
		*page_table = tmp|7; // 设置页目录项：页表物理地址 tmp，加上 P/R/W/U/S 位，即 7
		page_table = (unsigned long *) tmp; // 让 page_table 指向刚分配的页表
	} // 页表准备完成
	page_table[(address>>12) & 0x3ff] = page | 7;	/* P=1,R/W=1,U/S=1 */ // 用 address 中间 10 位定位页表项，写入物理页 page 并设置 P/R/W/U/S 位，完成映射
/* no need for invalidate */ // 中文：这里通常建立的是原本不存在的映射，TLB 中没有该线性地址的旧缓存，因此不必刷新页变换高速缓存
	return page; // 返回已经建立映射的物理页地址
} // 函数体结束

/**
 * un_wp_page - 解除页表项的写保护并完成写时复制
 * @table_entry: 指向目标页表项的指针
 *
 * 若物理页只被当前进程引用，直接恢复可写并刷新 TLB；
 * 否则分配新页、复制旧页内容、更新页表并减少旧页引用计数。
 */
void un_wp_page(unsigned long * table_entry)
{
	unsigned long old_page,new_page;

	old_page = 0xfffff000 & *table_entry;
	if (old_page >= LOW_MEM && mem_map[MAP_NR(old_page)]==1) {	/* 未被共享 */
		*table_entry |= 2;
		invalidate();
		return;
	}
	if (!(new_page=get_free_page()))
		oom();
	if (old_page >= LOW_MEM)
		mem_map[MAP_NR(old_page)]--;  // 旧页面引用计数减一
	*table_entry = new_page | 7;
	invalidate();
	copy_page(old_page,new_page);	/* 复制旧页内容到新页 */
}	

/*
 * This routine handles present pages, when users try to write
 * to a shared page. It is done by copying the page to a new address
 * and decrementing the shared-page counter for the old page.
 *
 * If it's in code space we exit with a segment error.
 */
/**
 * do_wp_page - 处理写保护异常
 * @error_code: 页面异常错误码，P=1 表示页面已存在
 * @address: 引发写保护异常的线性地址
 *
 * 由 page.s 在 error_code.P=1 时调用，计算 address 对应的页表项，
 * 交给 un_wp_page() 复制页面或解除写保护。
 */
void do_wp_page(unsigned long error_code,unsigned long address)
{
#if 0
/* we cannot do this yet: the estdio library writes to code space */
/* stupid, stupid. I really want the libc.a from GNU */
	if (CODE_SPACE(address))
		do_exit(SIGSEGV);
#endif
	un_wp_page((unsigned long *)
		(((address>>10) & 0xffc) + (0xfffff000 &
		*((unsigned long *) ((address>>20) &0xffc)))));

}

/**
 * write_verify - 主动检查并解除线性地址的写保护
 * @address: 待检查的线性地址
 *
 * 若该地址对应页已存在但只读，立即调用 un_wp_page() 完成写时复制。
 * 内核写用户空间前由 verify_area() 调用。
 */
void write_verify(unsigned long address)
{
	unsigned long page;

	if (!( (page = *((unsigned long *) ((address>>20) & 0xffc)) )&1))
		return;
	page &= 0xfffff000;
	page += ((address>>10) & 0xffc);
	if ((3 & *(unsigned long *) page) == 1)  /* non-writeable, present */
		un_wp_page((unsigned long *) page);
	return;
}

/**
 * get_empty_page - 为线性地址分配并映射一个匿名零页
 * @address: 需要建立映射的线性地址
 *
 * 分配空闲物理页并映射到 address；若分配或映射失败，释放已分配页面并触发 OOM。
 */
void get_empty_page(unsigned long address)
{
	unsigned long tmp;

	if (!(tmp=get_free_page()) || !put_page(tmp,address)) {
		free_page(tmp);		/* 0 is ok - ignored */
		oom();
	}
}

/*
 * try_to_share() checks the page at address "address" in the task "p",
 * to see if it exists, and if it is clean. If so, share it with the current
 * task.
 *
 * NOTE! This assumes we have checked that p != current, and that they
 * share the same executable.
 */
/**
 * try_to_share - 尝试与任务 p 共享可执行文件页面
 * @address: 相对当前数据空间的页面地址
 * @p: 可能共享页面的任务
 *
 * 检查 p 中 address 对应页面是否存在且未被写过（clean），且物理页位于主内存区。
 * 成功时两个页表项都设为只读，并增加物理页引用计数。
 *
 * Return: 成功共享返回 1；条件不满足返回 0。
 */
static int try_to_share(unsigned long address, struct task_struct * p)
{
	unsigned long from;
	unsigned long to;
	unsigned long from_page;
	unsigned long to_page;
	unsigned long phys_addr;

	from_page = to_page = ((address>>20) & 0xffc);
	from_page += ((p->start_code>>20) & 0xffc);
	to_page += ((current->start_code>>20) & 0xffc);
/* is there a page-directory at from? */
	from = *(unsigned long *) from_page;
	if (!(from & 1))
		return 0;
	from &= 0xfffff000;
	from_page = from + ((address>>10) & 0xffc);
	phys_addr = *(unsigned long *) from_page;
/* is the page clean and present? */
	if ((phys_addr & 0x41) != 0x01)	/* 必须存在且未被写过 */
		return 0;
	phys_addr &= 0xfffff000;
	if (phys_addr >= HIGH_MEMORY || phys_addr < LOW_MEM)
		return 0;
	to = *(unsigned long *) to_page;
	if (!(to & 1))
		if (to = get_free_page())
			*(unsigned long *) to_page = to | 7;
		else
			oom();
	to &= 0xfffff000;
	to_page = to + ((address>>10) & 0xffc);
	if (1 & *(unsigned long *) to_page)
		panic("try_to_share: to_page already exists");
/* share them: write-protect */
	*(unsigned long *) from_page &= ~2;	/* 共享页改为只读 */
	*(unsigned long *) to_page = *(unsigned long *) from_page;
	invalidate();
	phys_addr -= LOW_MEM;
	phys_addr >>= 12;
	mem_map[phys_addr]++;
	return 1;
}

/*
 * share_page() tries to find a process that could share a page with
 * the current one. Address is the address of the wanted page relative
 * to the current data space.
 *
 * We first check if it is at all feasible by checking executable->i_count.
 * It should be >1 if there are other tasks sharing this inode.
 */
/**
 * share_page - 查找可共享同一可执行文件页面的任务
 * @address: 相对当前数据空间的页面地址
 *
 * 当当前进程的可执行文件被多个任务共享时，遍历任务数组，
 * 对使用同一 executable 的其他任务调用 try_to_share()。
 *
 * Return: 成功共享页面返回 1；无可执行文件、共享计数不足或无任务可共享时返回 0。
 */
static int share_page(unsigned long address)
{
	struct task_struct ** p;

	if (!current->executable)
		return 0;
	if (current->executable->i_count < 2)
		return 0;
	for (p = &LAST_TASK ; p > &FIRST_TASK ; --p) {
		if (!*p)
			continue;
		if (current == *p)
			continue;
		if ((*p)->executable != current->executable)
			continue;
		if (try_to_share(address,*p))
			return 1;
	}
	return 0;
}

/**
 * do_no_page - 处理缺页异常并按需建立页面
 * @error_code: 页面异常错误码
 * @address: 引发缺页的线性地址
 *
 * 若地址超出可执行文件数据范围或进程没有可执行文件，分配匿名零页；
 * 否则尝试与共享同一 executable 的任务共享页面，或分配物理页并从文件读入
 * 4 个 1KB 块、清零页尾，最后建立映射。映射失败时释放页面并触发 OOM。
 */
void do_no_page(unsigned long error_code,unsigned long address) // 处理线性地址 address 的缺页异常：补齐页面内容并建立映射
{ // 函数体开始
	int nr[4]; // 保存一页对应的 4 个文件逻辑块号，每个块通常为 1KB
	unsigned long tmp; // 先保存页相对 start_code 的偏移，后面复用作页尾清零指针
	unsigned long page; // 新申请物理页的物理地址
	int block,i; // block 是文件逻辑块号；i 是循环计数

	address &= 0xfffff000; // 将缺页地址向下按 4KB 页对齐，得到该页起始线性地址
	tmp = address - current->start_code;	/* 页在进程地址空间中的偏移 */ // 计算该页相对进程代码段基址的偏移，即用户空间内的页偏移
	if (!current->executable || tmp >= current->end_data) {	/* 超出文件数据区：匿名页 */ // 进程没有可执行文件，或页偏移超出已初始化数据区，应分配匿名页
		get_empty_page(address); // 申请一个全零物理页并映射到 address，供 BSS、堆栈等匿名区域使用
		return; // 匿名页已处理，返回后 CPU 重新执行引发缺页的指令
	}
	if (share_page(tmp)) // 尝试与执行同一可执行文件的其他任务共享干净的只读页面
		return; // 共享成功，无需再从文件读取，直接返回
	if (!(page = get_free_page())) // 申请一页物理内存用于装入可执行文件页面
		oom(); // 没有空闲物理页时触发 OOM，终止当前进程
/* remember that 1 block is used for header */ // 中文：注意，可执行文件第 0 个 1KB 块是文件头，页面数据从第 1 块开始
	block = 1 + tmp/BLOCK_SIZE;	/* 可执行文件第0块是文件头，数据从第1块开始 */ // 计算该页在文件中的起始逻辑块号：跳过文件头，再按页偏移换算
	for (i=0 ; i<4 ; block++,i++)	/* 一页4KB = 4个1KB块 */ // 一页 4KB 需要读取 4 个 1KB 文件块
		nr[i] = bmap(current->executable,block); // 把文件逻辑块号 block 映射为设备物理块号并保存到 nr[i]
	bread_page(page,current->executable->i_dev,nr); // 从设备 i_dev 按 nr[] 读取 4 个块到物理页 page
	i = tmp + 4096 - current->end_data;	/* 页尾超出 end_data 的部分需要清零 */ // 计算该页尾部有多少字节不属于文件数据，需要清零
	tmp = page + 4096; // tmp 改为指向物理页末尾，准备从后向前清零
	while (i-- > 0) { // 从页尾向前清零 i 个字节
		tmp--; // 清零指针前移一个字节
		*(char *)tmp = 0; // 把该字节置 0，避免页尾残留文件中的旧内容
	}
	if (put_page(page,address)) // 建立 address 到物理页 page 的页表映射
		return; // 映射成功，返回后 CPU 重新执行缺页指令
	free_page(page); // 映射失败，释放刚申请的物理页
	oom(); // 内存不足或映射失败，终止当前进程
} // 函数体结束

/**
 * mem_init - 初始化物理页分配位图
 * @start_mem: 可分页主内存区起始地址
 * @end_mem: 实际物理内存末尾地址
 *
 * 设置 HIGH_MEMORY，先把所有物理页标记为 USED，
 * 再把 [start_mem,end_mem) 范围对应的 mem_map[] 项清零，表示这些页可分配。
 */
void mem_init(long start_mem, long end_mem)
{
	int i;

	HIGH_MEMORY = end_mem;
	for (i=0 ; i<PAGING_PAGES ; i++)
		mem_map[i] = USED;	/* 先假定所有页都被占用 */
	i = MAP_NR(start_mem);
	end_mem -= start_mem;
	end_mem >>= 12;
	while (end_mem-->0)
		mem_map[i++]=0;
}

/**
 * calc_mem - 统计并打印内存使用情况
 *
 * 输出空闲页数，以及每个已使用的页目录项所对应的页数，供调试观察内存使用。
 */
void calc_mem(void)
{
	int i,j,k,free=0;
	long * pg_tbl;

	for(i=0 ; i<PAGING_PAGES ; i++)
		if (!mem_map[i]) free++;
	printk("%d pages free (of %d)\n\r",free,PAGING_PAGES);
	for(i=2 ; i<1024 ; i++) {
		if (1&pg_dir[i]) {
			pg_tbl=(long *) (0xfffff000 & pg_dir[i]);
			for(j=k=0 ; j<1024 ; j++)
				if (pg_tbl[j]&1)
					k++;
			printk("Pg-dir[%d] uses %d pages\n",i,k);
		}
	}
}
