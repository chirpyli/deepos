/*
 * malloc.c --- a general purpose kernel memory allocator for Linux.
 * 
 * Written by Theodore Ts'o (tytso@mit.edu), 11/29/91
 *
 * This routine is written to be as fast as possible, so that it
 * can be called from the interrupt level.
 *
 * Limitations: maximum size of memory we can allocate using this routine
 *	is 4k, the size of a page in Linux.
 *
 * The general game plan is that each page (called a bucket) will only hold
 * objects of a given size.  When all of the object on a page are released,
 * the page can be returned to the general free pool.  When malloc() is
 * called, it looks for the smallest bucket size which will fulfill its
 * request, and allocate a piece of memory from that bucket pool.
 *
 * Each bucket has as its control block a bucket descriptor which keeps 
 * track of how many objects are in use on that page, and the free list
 * for that page.  Like the buckets themselves, bucket descriptors are
 * stored on pages requested from get_free_page().  However, unlike buckets,
 * pages devoted to bucket descriptor pages are never released back to the
 * system.  Fortunately, a system should probably only need 1 or 2 bucket
 * descriptor pages, since a page can hold 256 bucket descriptors (which
 * corresponds to 1 megabyte worth of bucket pages.)  If the kernel is using 
 * that much allocated memory, it's probably doing something wrong.  :-)
 *
 * Note: malloc() and free() both call get_free_page() and free_page()
 *	in sections of code where interrupts are turned off, to allow
 *	malloc() and free() to be safely called from an interrupt routine.
 *	(We will probably need this functionality when networking code,
 *	particularily things like NFS, is added to Linux.)  However, this
 *	presumes that get_free_page() and free_page() are interrupt-level
 *	safe, which they may not be once paging is added.  If this is the
 *	case, we will need to modify malloc() to keep a few unused pages
 *	"pre-allocated" so that it can safely draw upon those pages if
 * 	it is called from an interrupt routine.
 *
 * 	Another concern is that get_free_page() should not sleep; if it 
 *	does, the code is carefully ordered so as to avoid any race 
 *	conditions.  The catch is that if malloc() is called re-entrantly, 
 *	there is a chance that unecessary pages will be grabbed from the 
 *	system.  Except for the pages for the bucket descriptor page, the 
 *	extra pages will eventually get released back to the system, though,
 *	so it isn't all that bad.
 */

/*
 * malloc.c - Linux 的通用内核内存分配函数。
 *
 * 由 Theodore Ts'o (tytso@mit.edu) 编写于 1991/11/29。
 *
 * 该函数被编写得尽可能快，以便可以在中断级别调用。
 *
 * 限制：使用该函数一次所能分配的最大内存为 4K，即 Linux 中内存页面的大小。
 *
 * 编写该函数所遵循的基本原则是：每一页（称为一个桶，bucket）只存放给定大小的对象。
 * 当一页中的所有对象都被释放后，该页可以返回通用空闲内存池。调用 malloc() 时，
 * 它会寻找能满足请求的最小桶尺寸，并从该桶池中分配一块内存。
 *
 * 每个桶都有一个作为控制块的桶描述符（bucket descriptor），其中记录了该页上有多少个
 * 对象正在使用，以及该页的空闲对象链表。与桶本身一样，桶描述符也存放在通过
 * get_free_page() 申请的页面上；但不同的是，专用于桶描述符的页面永远不会释放回系统。
 * 所幸一个系统通常只需要 1 到 2 页桶描述符：一页可容纳 256 个桶描述符，
 * 对应 1MB 的桶页面。如果内核真的分配了这么多内存，那多半是哪里出错了。:-)
 *
 * 注意：malloc() 和 free() 都在关中断的代码段中调用 get_free_page() 和 free_page()，
 * 以便 malloc() 和 free() 可以安全地在中断处理程序中调用（以后加入网络代码，
 * 特别是 NFS 之类的功能时，大概会需要这一能力）。不过这假定 get_free_page() 和
 * free_page() 是中断级安全的；一旦加入分页机制，这一点可能不再成立。若真如此，
 * 就需要修改 malloc()，预先保留若干未使用页面（“预分配”），以便在中断处理程序中
 * 调用时可以从这些页面中安全取用。
 *
 * 另一个需要关注的问题是 get_free_page() 不应睡眠；如果它会睡眠，代码中的顺序
 * 经过刻意安排，以避免竞态条件。麻烦在于，如果 malloc() 被重入调用，就有可能
 * 从系统中多取一些页面。不过除了桶描述符页面之外，这些多取的页面最终都会归还系统，
 * 所以问题并不算严重。
 */

#include <linux/kernel.h>
#include <linux/mm.h>
#include <asm/system.h>

/* 桶描述符结构：每个 16 字节。 */
struct bucket_desc {	/* 16 bytes */
	void			*page;			/* 该描述符所对应的内存页指针。 */
	struct bucket_desc	*next;			/* 指向下一个桶描述符。 */
	void			*freeptr;		/* 指向本桶内空闲内存对象的指针。 */
	unsigned short		refcnt;			/* 本页中对象的使用计数。 */
	unsigned short		bucket_size;		/* 本描述符对应桶的大小。 */
};

/* 桶目录结构：每个 8 字节。 */
struct _bucket_dir {	/* 8 bytes */
	int			size;			/* 该桶的大小（字节数）。 */
	struct bucket_desc	*chain;			/* 该目录项下的桶描述符链表头指针。 */
};

/*
 * The following is the where we store a pointer to the first bucket
 * descriptor for a given size.  
 *
 * If it turns out that the Linux kernel allocates a lot of objects of a
 * specific size, then we may want to add that specific size to this list,
 * since that will allow the memory to be allocated more efficiently.
 * However, since an entire page must be dedicated to each specific size
 * on this list, some amount of temperance must be exercised here.
 *
 * Note that this list *must* be kept in order.
 */
/*
 * 下面存放给定大小的第一个桶描述符的指针。
 *
 * 如果发现 Linux 内核大量分配某种特定大小的对象，可以把该大小加入此表，
 * 这样内存分配会更高效。不过，由于表中每一种大小都要单独占用一整页，
 * 因此在这里必须有所克制。
 *
 * 注意：该表必须保持有序。
 */
struct _bucket_dir bucket_dir[] = {
	{ 16,	(struct bucket_desc *) 0},	/* 16 字节大小的内存对象 */
	{ 32,	(struct bucket_desc *) 0},	/* 32 字节大小的内存对象 */
	{ 64,	(struct bucket_desc *) 0},	/* 64 字节大小的内存对象 */
	{ 128,	(struct bucket_desc *) 0},	/* 128 字节大小的内存对象 */
	{ 256,	(struct bucket_desc *) 0},	/* 256 字节大小的内存对象 */
	{ 512,	(struct bucket_desc *) 0},	/* 512 字节大小的内存对象 */
	{ 1024,	(struct bucket_desc *) 0},	/* 1024 字节大小的内存对象 */
	{ 2048, (struct bucket_desc *) 0},	/* 2048 字节大小的内存对象 */
	{ 4096, (struct bucket_desc *) 0},	/* 4096 字节大小的内存对象，即一页 */
	{ 0,    (struct bucket_desc *) 0}};   /* End of list marker / 链表结束标志 */

/*
 * This contains a linked list of free bucket descriptor blocks
 */
/*
 * 该链表保存空闲的桶描述符块。
 */
struct bucket_desc *free_bucket_desc = (struct bucket_desc *) 0;

/*
 * This routine initializes a bucket description page.
 */
/**
 * init_bucket_desc - 初始化一个桶描述符页面
 *
 * 分配一页内存，在其上建立空闲桶描述符链表，并令 free_bucket_desc 指向第一个空闲描述符。
 * 把新链表挂到全局链表头的操作放在最后，以避免 get_free_page() 睡眠导致重入时的竞态条件。
 */
static inline void init_bucket_desc()
{
	struct bucket_desc *bdesc, *first;
	int	i;
	
	/* 申请一页内存，用于存放桶描述符；若失败则显示信息并死机。 */
	first = bdesc = (struct bucket_desc *) get_free_page();
	if (!bdesc)
		panic("Out of memory in init_bucket_desc()");
	/* 首先计算一页中可容纳的桶描述符数量，然后对它们建立单向链接。 */
	for (i = PAGE_SIZE/sizeof(struct bucket_desc); i > 1; i--) {
		bdesc->next = bdesc+1;
		bdesc++;
	}
	/*
	 * This is done last, to avoid race conditions in case 
	 * get_free_page() sleeps and this routine gets called again....
	 */
	/*
	 * 这一步放在最后处理，是为了避免 get_free_page() 睡眠时本函数被再次调用所引起的竞态条件。
	 */
	/* 将新建的空闲桶描述符链表挂到全局链表头。 */
	bdesc->next = free_bucket_desc;
	free_bucket_desc = first;
}

/**
 * malloc - 从桶式内存池中分配一个对象
 * @len: 请求的内存块长度
 *
 * 扫描桶目录找到能满足请求的最小桶，必要时新建桶并在关中断状态下避免竞态。
 * 从描述符的空闲链表中取出对象，增加引用计数后返回。
 *
 * Return: 成功返回指向分配内存的指针；原注释说明失败返回 NULL，当前实现遇超大请求或内存不足时 panic。
 */
void *malloc(unsigned int len)
{
	struct _bucket_dir	*bdir;
	struct bucket_desc	*bdesc;
	void			*retval;

	/*
	 * First we search the bucket_dir to find the right bucket change
	 * for this request.
	 */
	/* 扫描桶目录，选取适合请求内存块大小的目录项对应的描述符链表。 */
	for (bdir = bucket_dir; bdir->size; bdir++)
		if (bdir->size >= len)
			break;
	/* 若扫描完目录仍未找到合适目录项，说明请求超过本函数的最大分配长度（一页），显示错误并死机。 */
	if (!bdir->size) {
		printk("malloc called with impossibly large argument (%d)\n",
			len);
		panic("malloc: bad arg");
	}
	/*
	 * Now we search for a bucket descriptor which has free space
	 */
	/* 关中断，避免竞态条件。 */
	cli();	/* Avoid race conditions */
	/* 在相应目录项的桶描述符链表中查找具有空闲空间的描述符；freeptr 非空即找到。 */
	for (bdesc = bdir->chain; bdesc; bdesc = bdesc->next) 
		if (bdesc->freeptr)
			break;
	/*
	 * If we didn't find a bucket with free space, then we'll 
	 * allocate a new one.
	 */
	/* 若没有找到具有空闲空间的桶描述符，就需要新建一个。 */
	if (!bdesc) {
		char		*cp;
		int		i;

		/* 若 free_bucket_desc 仍为空，说明是第一次调用本函数，或链表中所有空闲描述符都已用完；
		 * 此时需要申请一页内存，并在其上建立空闲桶描述符链表。 */
		if (!free_bucket_desc)	
			init_bucket_desc();
		/* 取链表头的空闲桶描述符，并令 free_bucket_desc 指向下一个。 */
		bdesc = free_bucket_desc;
		free_bucket_desc = bdesc->next;
		/* 初始化新描述符：引用数为 0，桶大小等于相应目录项的大小；
		 * 申请一页内存，page 和 freeptr 都指向该页起始处，因为此时整页都是空闲的。 */
		bdesc->refcnt = 0;
		bdesc->bucket_size = bdir->size;
		bdesc->page = bdesc->freeptr = (void *) cp = get_free_page();
		/* 若内存页分配失败，显示出错误信息并死机。 */
		if (!cp)
			panic("Out of memory in kernel malloc()");
		/* Set up the chain of free objects */
		/* 在该页空闲内存中建立空闲对象链表。 */
		/* 以目录项指定的桶大小作为对象长度划分页面，并把每个对象开头的 4 字节
		 * 设置成指向下一个对象的指针。 */
		for (i=PAGE_SIZE/bdir->size; i > 1; i--) {
			*((char **) cp) = cp + bdir->size;
			cp += bdir->size;
		}
		/* 最后一个对象开头处的指针设置为 NULL。 */
		*((char **) cp) = 0;
		/* 将新描述符插入对应目录项的描述符链表头。 */
		bdesc->next = bdir->chain; /* OK, link it in! */
		bdir->chain = bdesc;
	}
	/* 返回值等于该描述符对应页面的当前空闲指针；随后调整 freeptr 指向下一个空闲对象，
	 * 并使描述符中该页对象的引用计数加 1。 */
	retval = (void *) bdesc->freeptr;
	bdesc->freeptr = *((void **) retval);
	bdesc->refcnt++;
	/* 最后开中断，返回指向空闲内存对象的指针。 */
	sti();	/* OK, we're safe again */
	return(retval);
}

/*
 * Here is the free routine.  If you know the size of the object that you
 * are freeing, then free_s() will use that information to speed up the
 * search for the bucket descriptor.
 * 
 * We will #define a macro so that "free(x)" is becomes "free_s(x, 0)"
 */
/**
 * free_s - 释放桶内存对象
 * @obj: 要释放的对象指针
 * @size: 对象大小；为 0 时通过页面地址搜索描述符
 *
 * 根据 obj 所在页面搜索桶描述符，把对象放回空闲链表并减少引用计数。
 * 若知道对象大小，free_s() 可用它加快描述符搜索；宏 free(x) 展开为 free_s(x, 0)。
 * 引用计数归零时释放对应页面并把描述符归还空闲链表。
 */
void free_s(void *obj, int size)
{
	void		*page;
	struct _bucket_dir	*bdir;
	struct bucket_desc	*bdesc, *prev;

	/* Calculate what page this object lives in */
	/* 计算该对象所在页面的起始地址（用页面长度进行位与运算）。 */
	page = (void *)  ((unsigned long) obj & 0xfffff000);
	/* Now search the buckets looking for that page */
	/* 现在搜索桶目录表中链接的桶描述符，寻找该页面对应的描述符。 */
	for (bdir = bucket_dir; bdir->size; bdir++) {
		prev = 0;
		/* If size is zero then this conditional is always false */
		/* 若参数 size 为 0，则下面的条件恒为 false。 */
		if (bdir->size < size)
			continue;
		/* 搜索相应目录项中的所有描述符；若某描述符的 page 与 page 相等，表示找到，
		 * 跳转到 found；否则用 prev 记录当前描述符，作为其前一项。 */
		for (bdesc = bdir->chain; bdesc; bdesc = bdesc->next) {
			if (bdesc->page == page) 
				goto found;
			prev = bdesc;
		}
	}
	/* 若搜索完所有目录项仍未找到指定页面，显示出错误信息并死机。 */
	panic("Bad address passed to kernel free_s()");
found:
	/* 找到相应的桶描述符后关中断；然后把释放的对象放入空闲对象链表，并将引用计数减 1。 */
	cli(); /* To avoid race conditions */
	*((void **)obj) = bdesc->freeptr;
	bdesc->freeptr = obj;
	bdesc->refcnt--;
	/* 若引用计数已等于 0，就可以释放对应的内存页和该桶描述符。 */
	if (bdesc->refcnt == 0) {
		/*
		 * We need to make sure that prev is still accurate.  It
		 * may not be, if someone rudely interrupted us....
		 */
		/* 我们需要确保 prev 仍然准确；若在搜索过程中被中断打断，它可能已经失效。 */
		/* 若 prev 已不是所找到描述符的前一项，就重新从链表头搜索它的前一项。 */
		if ((prev && (prev->next != bdesc)) ||
		    (!prev && (bdir->chain != bdesc)))
			for (prev = bdir->chain; prev; prev = prev->next)
				if (prev->next == bdesc)
					break;
		/* 若找到前一项，则从链表中摘除当前描述符。 */
		if (prev)
			prev->next = bdesc->next;
		else {
			/* 若 prev 为 NULL，说明当前描述符应是目录项的链首；
			 * 若不是，则说明链表已损坏，显示出错误信息并死机。
			 * 随后令 chain 指向下一个描述符。 */
			if (bdir->chain != bdesc)
				panic("malloc bucket chains corrupted");
			bdir->chain = bdesc->next;
		}
		/* 释放当前描述符所对应的内存页面，并把描述符插入空闲桶描述符链表头。 */
		free_page((unsigned long) bdesc->page);
		bdesc->next = free_bucket_desc;
		free_bucket_desc = bdesc;
	}
	/* 开中断，返回。 */
	sti();
	return;
}

