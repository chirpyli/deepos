/*
 *  linux/fs/namei.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * Some corrections by tytso.
 */

/*
 * 文件名解析（namei）模块：
 * 本文件是 Linux 0.11 内核源码中最长的文件之一（700 多行），核心功能是把
 * 用户给出的路径名（如 /usr/bin/vi）逐级解析成对应文件的 i 节点。
 * 目录在 MINIX 文件系统中就是一个普通文件，其数据块中存放着若干 16 字节的
 * 目录项（dir_entry），每项包含 14 字节的文件名和 2 字节的 i 节点号。
 *
 * 解析路径时，从根目录 i 节点或当前工作目录 i 节点出发，依次在目录数据块中
 * 查找下一级名字，直到取到最终文件的 i 节点。每个目录中都有两个特殊目录项：
 * '.' 指向目录自身，'..' 指向父目录，因此向上查找只需取出 '..' 的 i 节点号。
 *
 * 本文件中的主要函数：
 *   permission()  - 检查文件读/写/执行权限；
 *   match()       - 比较用户空间中的文件名与目录项；
 *   find_entry()  - 在指定目录中查找名字对应的目录项；
 *   add_entry()   - 在指定目录中新增一个目录项；
 *   get_dir()     - 逐级解析路径，返回路径中最末一级目录的 i 节点；
 *   dir_namei()   - 返回指定路径名的父目录 i 节点及其中最后一段名字；
 *   namei()       - 根据路径名取得文件 i 节点（供 chmod 等简单系统调用使用）；
 *   open_namei()  - open() 使用的 namei，几乎就是整个打开文件的处理过程；
 *   sys_mknod()、sys_mkdir()、sys_rmdir()、sys_unlink()、sys_link()
 *                 - 建立节点/目录、删除目录/文件、建立硬链接。
 */

#include <linux/sched.h>
#include <linux/kernel.h>
#include <asm/segment.h>

#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <const.h>
#include <sys/stat.h>

/*
 * 访问模式转换表：用 open() 的存取模式（O_RDONLY/O_WRONLY/O_RDWR）作下标，
 * 取出对应的权限位组合（4=读、2=写、6=读写、0xff 表示三种模式都可）。
 */
#define ACC_MODE(x) ("\004\002\006\377"[(x)&O_ACCMODE])

/*
 * comment out this line if you want names > NAME_LEN chars to be
 * truncated. Else they will be disallowed.
 */
/*
 * 如果希望长度超过 NAME_LEN 的文件名被截断，就注释掉下面这一行定义；
 * 否则超长文件名将被视为非法而遭拒绝。
 */
/* #define NO_TRUNCATE */

#define MAY_EXEC 1		/* 需要可执行权限 */
#define MAY_WRITE 2		/* 需要可写权限 */
#define MAY_READ 4		/* 需要可读权限 */

/*
 *	permission()
 *
 * is used to check for read/write/execute permissions on a file.
 * I don't know if we should look at just the euid or both euid and
 * uid, but that should be easily changed.
 */
/**
 * permission - 检查文件的读/写/执行权限
 * @inode: 文件的 i 节点
 * @mask: 所需权限，MAY_READ/MAY_WRITE/MAY_EXEC 的组合
 *
 * 先排除已删除的文件（i_nlinks 为 0），再根据有效用户/组 ID 把 i_mode 右移到
 * 属主/属组/其他对应的位置，最后与 mask 比较；超级用户直接放行。
 *
 * Return: 允许返回 1，拒绝返回 0。
 */
static int permission(struct m_inode * inode,int mask)
{
	int mode = inode->i_mode;

/* special case: not even root can read/write a deleted file */
/* 特殊情况：即使超级用户也不能读/写一个已被删除的文件 */
	if (inode->i_dev && !inode->i_nlinks)
		return 0;
	else if (current->euid==inode->i_uid)
		mode >>= 6;		/* 取属主权限位 */
	else if (current->egid==inode->i_gid)
		mode >>= 3;		/* 取属组权限位 */
	if (((mode & mask & 0007) == mask) || suser())
		return 1;
	return 0;
}

/*
 * ok, we cannot use strncmp, as the name is not in our data space.
 * Thus we'll have to use match. No big problem. Match also makes
 * some sanity tests.
 *
 * NOTE! unlike strncmp, match returns 1 for success, 0 for failure.
 */
/**
 * match - 比较文件名与目录项是否匹配
 * @len: 文件名长度
 * @name: 用户空间中的文件名
 * @de: 目录项
 *
 * 由于 name 位于用户数据空间，不能直接用 strncmp；先用几个合理性检查排除
 * 无效目录项和超长名字，再用 fs; repe; cmpsb 逐字节比较。
 *
 * Return: 匹配成功返回 1，失败返回 0（与 strncmp 相反）。
 */
static int match(int len,const char * name,struct dir_entry * de)
{
	register int same __asm__("ax");

	if (!de || !de->inode || len > NAME_LEN)
		return 0;
	if (len < NAME_LEN && de->name[len])
		return 0;
	__asm__("cld\n\t"
		"fs ; repe ; cmpsb\n\t"
		"setz %%al"
		:"=a" (same)
		:"0" (0),"S" ((long) name),"D" ((long) de->name),"c" (len)
		:"cx","di","si");
	return same;
}

/*
 *	find_entry()
 *
 * finds an entry in the specified directory with the wanted name. It
 * returns the cache buffer in which the entry was found, and the entry
 * itself (as a parameter - res_dir). It does NOT read the inode of the
 * entry - you'll have to do that yourself if you want to.
 *
 * This also takes care of the few special cases due to '..'-traversal
 * over a pseudo-root and a mount point.
 */
/**
 * find_entry - 在指定目录中查找名字对应的目录项
 * @dir: 指向目录 i 节点指针的指针，查找 '..' 时可能被替换
 * @name: 用户空间中的文件名
 * @namelen: 文件名长度
 * @res_dir: 用于返回找到的目录项指针
 *
 * 逐块扫描目录数据块并调用 match() 比较目录项。只返回目录项本身，不读取其
 * i 节点；还处理 '..' 越过伪根（进程根目录）和挂载点的特殊情况。
 *
 * Return: 成功返回目录项所在的高速缓冲块（用完需 brelse()），找不到返回 NULL。
 */
static struct buffer_head * find_entry(struct m_inode ** dir,
	const char * name, int namelen, struct dir_entry ** res_dir)
{
	int entries;
	int block,i;
	struct buffer_head * bh;
	struct dir_entry * de;
	struct super_block * sb;

#ifdef NO_TRUNCATE
	if (namelen > NAME_LEN)
		return NULL;
#else
	if (namelen > NAME_LEN)
		namelen = NAME_LEN;	/* 未定义 NO_TRUNCATE 时截断超长文件名 */
#endif
	entries = (*dir)->i_size / (sizeof (struct dir_entry));	/* 目录中目录项总数 */
	*res_dir = NULL;
	if (!namelen)
		return NULL;
/* check for '..', as we might have to do some "magic" for it */
/* 检查是否为 '..'，因为对它需要做一些特殊处理 */
	if (namelen==2 && get_fs_byte(name)=='.' && get_fs_byte(name+1)=='.') {
/* '..' in a pseudo-root results in a faked '.' (just change namelen) */
/* 在伪根（进程根目录）中查找 '..' 时，把它当作 '.' 处理，只把长度改为 1 */
		if ((*dir) == current->root)
			namelen=1;
		else if ((*dir)->i_num == ROOT_INO) {
/* '..' over a mount-point results in 'dir' being exchanged for the mounted
   directory-inode. NOTE! We set mounted, so that we can iput the new dir */
/* 从文件系统根目录越过挂载点时，把 dir 换成被挂载文件系统的根目录 i 节点；
   注意这里替换了 *dir，以便调用者能正确释放新的目录 i 节点 */
			sb=get_super((*dir)->i_dev);
			if (sb->s_imount) {
				iput(*dir);
				(*dir)=sb->s_imount;
				(*dir)->i_count++;
			}
		}
	}
	if (!(block = (*dir)->i_zone[0]))
		return NULL;
	if (!(bh = bread((*dir)->i_dev,block)))
		return NULL;
	i = 0;
	de = (struct dir_entry *) bh->b_data;
	while (i < entries) {
		if ((char *)de >= BLOCK_SIZE+bh->b_data) {
			/* 当前缓冲块已扫描完，读取目录的下一块 */
			brelse(bh);
			bh = NULL;
			if (!(block = bmap(*dir,i/DIR_ENTRIES_PER_BLOCK)) ||
			    !(bh = bread((*dir)->i_dev,block))) {
				i += DIR_ENTRIES_PER_BLOCK;	/* 该块不存在，跳过整块 */
				continue;
			}
			de = (struct dir_entry *) bh->b_data;
		}
		if (match(namelen,name,de)) {
			*res_dir = de;
			return bh;
		}
		de++;
		i++;
	}
	brelse(bh);
	return NULL;
}

/*
 *	add_entry()
 *
 * adds a file entry to the specified directory, using the same
 * semantics as find_entry(). It returns NULL if it failed.
 *
 * NOTE!! The inode part of 'de' is left at 0 - which means you
 * may not sleep between calling this and putting something into
 * the entry, as someone else might have used it while you slept.
 */
/**
 * add_entry - 在指定目录中新增一个目录项
 * @dir: 目录 i 节点
 * @name: 用户空间中的文件名
 * @namelen: 文件名长度
 * @res_dir: 用于返回新增的目录项指针
 *
 * 语义与 find_entry() 类似：扫描目录数据块，必要时用 create_block() 扩展目录。
 * 找到空闲项后填入文件名并置缓冲区脏；返回的目录项中 inode 字段仍为 0，
 * 因此从本函数返回到写入 i 节点号之间不能睡眠。
 *
 * Return: 成功返回目录项所在的缓冲块，失败返回 NULL。
 */
static struct buffer_head * add_entry(struct m_inode * dir,
	const char * name, int namelen, struct dir_entry ** res_dir)
{
	int block,i;
	struct buffer_head * bh;
	struct dir_entry * de;

	*res_dir = NULL;
#ifdef NO_TRUNCATE
	if (namelen > NAME_LEN)
		return NULL;
#else
	if (namelen > NAME_LEN)
		namelen = NAME_LEN;
#endif
	if (!namelen)
		return NULL;
	if (!(block = dir->i_zone[0]))
		return NULL;
	if (!(bh = bread(dir->i_dev,block)))
		return NULL;
	i = 0;
	de = (struct dir_entry *) bh->b_data;
	while (1) {
		if ((char *)de >= BLOCK_SIZE+bh->b_data) {
			/* 当前块扫描完，为目录申请并读取下一块 */
			brelse(bh);
			bh = NULL;
			block = create_block(dir,i/DIR_ENTRIES_PER_BLOCK);
			if (!block)
				return NULL;
			if (!(bh = bread(dir->i_dev,block))) {
				i += DIR_ENTRIES_PER_BLOCK;
				continue;
			}
			de = (struct dir_entry *) bh->b_data;
		}
		if (i*sizeof(struct dir_entry) >= dir->i_size) {
			/* 已越过目录原有末尾，需要扩展目录长度 */
			de->inode=0;
			dir->i_size = (i+1)*sizeof(struct dir_entry);
			dir->i_dirt = 1;
			dir->i_ctime = CURRENT_TIME;
		}
		if (!de->inode) {
			/* 找到一个空闲目录项，填入文件名 */
			dir->i_mtime = CURRENT_TIME;
			for (i=0; i < NAME_LEN ; i++)
				de->name[i]=(i<namelen)?get_fs_byte(name+i):0;
			bh->b_dirt = 1;
			*res_dir = de;
			return bh;
		}
		de++;
		i++;
	}
	brelse(bh);
	return NULL;
}

/*
 *	get_dir()
 *
 * Getdir traverses the pathname until it hits the topmost directory.
 * It returns NULL on failure.
 */
/**
 * get_dir - 逐级解析路径返回最末一级目录
 * @pathname: 路径名
 *
 * 路径以 '/' 开头时从进程根目录开始，否则从当前工作目录开始。每解析一段名字
 * 都要求当前目录可进入（MAY_EXEC），在其中查找目录项并取得下一级 i 节点。
 *
 * Return: 成功返回最末一级目录的 i 节点；失败返回 NULL。
 */
static struct m_inode * get_dir(const char * pathname)
{
	char c;
	const char * thisname;
	struct m_inode * inode;
	struct buffer_head * bh;
	int namelen,inr,idev;
	struct dir_entry * de;

	if (!current->root || !current->root->i_count)
		panic("No root inode");
	if (!current->pwd || !current->pwd->i_count)
		panic("No cwd inode");
	if ((c=get_fs_byte(pathname))=='/') {
		inode = current->root;	/* 绝对路径：从根目录开始 */
		pathname++;
	} else if (c)
		inode = current->pwd;	/* 相对路径：从当前工作目录开始 */
	else
		return NULL;	/* empty name is bad */
	inode->i_count++;
	while (1) {
		thisname = pathname;
		if (!S_ISDIR(inode->i_mode) || !permission(inode,MAY_EXEC)) {
			iput(inode);
			return NULL;
		}
		for(namelen=0;(c=get_fs_byte(pathname++))&&(c!='/');namelen++)
			/* nothing */ ;
		if (!c)
			return inode;	/* 已到路径末尾，返回最末一级目录 */
		if (!(bh = find_entry(&inode,thisname,namelen,&de))) {
			iput(inode);
			return NULL;
		}
		inr = de->inode;
		idev = inode->i_dev;
		brelse(bh);
		iput(inode);
		if (!(inode = iget(idev,inr)))
			return NULL;
	}
}

/*
 *	dir_namei()
 *
 * dir_namei() returns the inode of the directory of the
 * specified name, and the name within that directory.
 */
/**
 * dir_namei - 返回路径名的父目录 i 节点及末段名字
 * @pathname: 路径名
 * @namelen: 用于返回末段名字的长度
 * @name: 用于返回末段名字的起始位置
 *
 * 先调用 get_dir() 取得路径中最末一级目录，再找出最后一个 '/' 之后的部分作为文件名。
 *
 * Return: 成功返回父目录 i 节点；失败返回 NULL。
 */
static struct m_inode * dir_namei(const char * pathname,
	int * namelen, const char ** name)
{
	char c;
	const char * basename;
	struct m_inode * dir;

	if (!(dir = get_dir(pathname)))
		return NULL;
	basename = pathname;
	while (c=get_fs_byte(pathname++))
		if (c=='/')
			basename=pathname;	/* 记住最后一个 '/' 之后的位置 */
	*namelen = pathname-basename-1;
	*name = basename;
	return dir;
}

/*
 *	namei()
 *
 * is used by most simple commands to get the inode of a specified name.
 * Open, link etc use their own routines, but this is enough for things
 * like 'chmod' etc.
 */
/**
 * namei - 根据路径名取得文件的 i 节点
 * @pathname: 路径名
 *
 * 用 dir_namei() 取得父目录和末段名字，再用 find_entry() 找到目录项并 iget()
 * 得到 i 节点；路径以 '/' 结尾时直接返回目录本身。供 chmod 等简单系统调用使用。
 *
 * Return: 成功返回文件 i 节点（并更新访问时间）；找不到文件时返回 NULL。
 */
struct m_inode * namei(const char * pathname)
{
	const char * basename;
	int inr,dev,namelen;
	struct m_inode * dir;
	struct buffer_head * bh;
	struct dir_entry * de;

	if (!(dir = dir_namei(pathname,&namelen,&basename)))
		return NULL;
	if (!namelen)			/* special case: '/usr/' etc */
		return dir;		/* 路径以 '/' 结尾时，返回该目录本身的 i 节点 */
	bh = find_entry(&dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		return NULL;
	}
	inr = de->inode;
	dev = dir->i_dev;
	brelse(bh);
	iput(dir);
	dir=iget(dev,inr);
	if (dir) {
		dir->i_atime=CURRENT_TIME;	/* 更新访问时间 */
		dir->i_dirt=1;
	}
	return dir;
}

/*
 *	open_namei()
 *
 * namei for open - this is in fact almost the whole open-routine.
 */
/**
 * open_namei - open() 使用的路径名解析
 * @pathname: 文件路径名
 * @flag: 打开标志
 * @mode: 创建文件时的权限
 * @res_inode: 用于返回文件的 i 节点
 *
 * 几乎就是整个打开文件的处理过程：解析父目录，若文件不存在且带 O_CREAT 则新建
 * i 节点并在父目录中登记；若已存在则检查 O_EXCL 和权限，并在 O_TRUNC 时截断文件。
 *
 * Return: 成功返回 0；失败返回负的错误码。
 */
int open_namei(const char * pathname, int flag, int mode,
	struct m_inode ** res_inode)
{
	const char * basename;
	int inr,dev,namelen;
	struct m_inode * dir, *inode;
	struct buffer_head * bh;
	struct dir_entry * de;

	if ((flag & O_TRUNC) && !(flag & O_ACCMODE))
		flag |= O_WRONLY;	/* 截断文件隐含要求写权限 */
	mode &= 0777 & ~current->umask;
	mode |= I_REGULAR;		/* 新文件一律为普通文件 */
	if (!(dir = dir_namei(pathname,&namelen,&basename)))
		return -ENOENT;
	if (!namelen) {			/* special case: '/usr/' etc */
		/* 路径指向目录本身且未要求创建/截断，则直接返回该目录 */
		if (!(flag & (O_ACCMODE|O_CREAT|O_TRUNC))) {
			*res_inode=dir;
			return 0;
		}
		iput(dir);
		return -EISDIR;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (!bh) {
		/* 目录项不存在：只有在带 O_CREAT 时才新建文件 */
		if (!(flag & O_CREAT)) {
			iput(dir);
			return -ENOENT;
		}
		if (!permission(dir,MAY_WRITE)) {
			iput(dir);
			return -EACCES;
		}
		inode = new_inode(dir->i_dev);
		if (!inode) {
			iput(dir);
			return -ENOSPC;
		}
		inode->i_uid = current->euid;
		inode->i_mode = mode;
		inode->i_dirt = 1;
		bh = add_entry(dir,basename,namelen,&de);
		if (!bh) {
			inode->i_nlinks--;	/* 登记失败，撤销新 i 节点 */
			iput(inode);
			iput(dir);
			return -ENOSPC;
		}
		de->inode = inode->i_num;
		bh->b_dirt = 1;
		brelse(bh);
		iput(dir);
		*res_inode = inode;
		return 0;
	}
	inr = de->inode;
	dev = dir->i_dev;
	brelse(bh);
	iput(dir);
	if (flag & O_EXCL)
		return -EEXIST;		/* 要求独占创建但文件已存在 */
	if (!(inode=iget(dev,inr)))
		return -EACCES;
	if ((S_ISDIR(inode->i_mode) && (flag & O_ACCMODE)) ||
	    !permission(inode,ACC_MODE(flag))) {
		/* 不能以读写方式打开目录，或权限不足 */
		iput(inode);
		return -EPERM;
	}
	inode->i_atime = CURRENT_TIME;
	if (flag & O_TRUNC)
		truncate(inode);	/* 按 O_TRUNC 要求把文件长度截为 0 */
	*res_inode = inode;
	return 0;
}

/**
 * sys_mknod - 建立文件或设备特殊文件
 * @filename: 文件路径名
 * @mode: 文件类型和权限
 * @dev: 设备号，块设备/字符设备文件保存到 i_zone[0]
 *
 * 只有超级用户可以调用。检查父目录可写且同名目录项不存在后，申请新 i 节点，
 * 设置类型和权限，并在父目录中登记目录项。
 *
 * Return: 成功返回 0；无权限返回 -EPERM，路径无效返回 -ENOENT，
 * 同名文件已存在返回 -EEXIST，无空间返回 -ENOSPC。
 */
int sys_mknod(const char * filename, int mode, int dev)
{
	const char * basename;
	int namelen;
	struct m_inode * dir, * inode;
	struct buffer_head * bh;
	struct dir_entry * de;
	
	if (!suser())
		return -EPERM;
	if (!(dir = dir_namei(filename,&namelen,&basename)))
		return -ENOENT;
	if (!namelen) {
		iput(dir);
		return -ENOENT;
	}
	if (!permission(dir,MAY_WRITE)) {
		iput(dir);
		return -EPERM;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (bh) {
		/* 同名目录项已存在，不能重复创建 */
		brelse(bh);
		iput(dir);
		return -EEXIST;
	}
	inode = new_inode(dir->i_dev);
	if (!inode) {
		iput(dir);
		return -ENOSPC;
	}
	inode->i_mode = mode;
	if (S_ISBLK(mode) || S_ISCHR(mode))
		inode->i_zone[0] = dev;		/* 设备文件在 i_zone[0] 保存设备号 */
	inode->i_mtime = inode->i_atime = CURRENT_TIME;
	inode->i_dirt = 1;
	bh = add_entry(dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		inode->i_nlinks=0;
		iput(inode);
		return -ENOSPC;
	}
	de->inode = inode->i_num;
	bh->b_dirt = 1;
	iput(dir);
	iput(inode);
	brelse(bh);
	return 0;
}

/**
 * sys_mkdir - 建立空目录
 * @pathname: 目录路径名
 * @mode: 新目录的权限
 *
 * 只有超级用户可以调用。为新目录申请 i 节点和一个数据块，写入 "." 和 ".."
 * 两个目录项，分别指向自身和父目录，再在父目录中登记并把父目录链接数加 1。
 *
 * Return: 成功返回 0；无权限返回 -EPERM，路径无效返回 -ENOENT，
 * 同名目录已存在返回 -EEXIST，无空间返回 -ENOSPC。
 */
int sys_mkdir(const char * pathname, int mode)
{
	const char * basename;
	int namelen;
	struct m_inode * dir, * inode;
	struct buffer_head * bh, *dir_block;
	struct dir_entry * de;

	if (!suser())
		return -EPERM;
	if (!(dir = dir_namei(pathname,&namelen,&basename)))
		return -ENOENT;
	if (!namelen) {
		iput(dir);
		return -ENOENT;
	}
	if (!permission(dir,MAY_WRITE)) {
		iput(dir);
		return -EPERM;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (bh) {
		brelse(bh);
		iput(dir);
		return -EEXIST;
	}
	inode = new_inode(dir->i_dev);
	if (!inode) {
		iput(dir);
		return -ENOSPC;
	}
	inode->i_size = 32;		/* 目录初始长度为两个目录项 */
	inode->i_dirt = 1;
	inode->i_mtime = inode->i_atime = CURRENT_TIME;
	if (!(inode->i_zone[0]=new_block(inode->i_dev))) {
		iput(dir);
		inode->i_nlinks--;
		iput(inode);
		return -ENOSPC;
	}
	inode->i_dirt = 1;
	if (!(dir_block=bread(inode->i_dev,inode->i_zone[0]))) {
		iput(dir);
		free_block(inode->i_dev,inode->i_zone[0]);
		inode->i_nlinks--;
		iput(inode);
		return -ERROR;
	}
	de = (struct dir_entry *) dir_block->b_data;
	de->inode=inode->i_num;		/* "." 目录项：指向自身 */
	strcpy(de->name,".");
	de++;
	de->inode = dir->i_num;		/* ".." 目录项：指向父目录 */
	strcpy(de->name,"..");
	inode->i_nlinks = 2;
	dir_block->b_dirt = 1;
	brelse(dir_block);
	inode->i_mode = I_DIRECTORY | (mode & 0777 & ~current->umask);
	inode->i_dirt = 1;
	bh = add_entry(dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		free_block(inode->i_dev,inode->i_zone[0]);
		inode->i_nlinks=0;
		iput(inode);
		return -ENOSPC;
	}
	de->inode = inode->i_num;
	bh->b_dirt = 1;
	dir->i_nlinks++;		/* 父目录多了一个子目录，链接数加 1 */
	dir->i_dirt = 1;
	iput(dir);
	iput(inode);
	brelse(bh);
	return 0;
}

/*
 * routine to check that the specified directory is empty (for rmdir)
 */
/**
 * empty_dir - 检查指定目录是否为空
 * @inode: 目录 i 节点
 *
 * 供 rmdir 使用。空目录只应包含 "." 和 ".." 两个目录项；若目录结构异常
 * （前两项不符或块读取失败）也视为非空。
 *
 * Return: 目录为空返回 1；非空或目录结构异常返回 0。
 */
static int empty_dir(struct m_inode * inode)
{
	int nr,block;
	int len;
	struct buffer_head * bh;
	struct dir_entry * de;

	len = inode->i_size / sizeof (struct dir_entry);
	if (len<2 || !inode->i_zone[0] ||
	    !(bh=bread(inode->i_dev,inode->i_zone[0]))) {
	    	printk("warning - bad directory on dev %04x\n",inode->i_dev);
		return 0;
	}
	de = (struct dir_entry *) bh->b_data;
	if (de[0].inode != inode->i_num || !de[1].inode || 
	    strcmp(".",de[0].name) || strcmp("..",de[1].name)) {
	    	printk("warning - bad directory on dev %04x\n",inode->i_dev);
		return 0;
	}
	nr = 2;
	de += 2;			/* 跳过 "." 和 ".." */
	while (nr<len) {
		if ((void *) de >= (void *) (bh->b_data+BLOCK_SIZE)) {
			/* 当前块检查完，转到目录的下一块 */
			brelse(bh);
			block=bmap(inode,nr/DIR_ENTRIES_PER_BLOCK);
			if (!block) {
				nr += DIR_ENTRIES_PER_BLOCK;
				continue;
			}
			if (!(bh=bread(inode->i_dev,block)))
				return 0;
			de = (struct dir_entry *) bh->b_data;
		}
		if (de->inode) {
			/* 还有非空目录项，目录非空 */
			brelse(bh);
			return 0;
		}
		de++;
		nr++;
	}
	brelse(bh);
	return 1;
}

/**
 * sys_rmdir - 删除空目录
 * @name: 目录路径名
 *
 * 只有超级用户可以调用。被删目录必须为空、不是挂载点或仍被使用的目录，
 * 且不能是 "."；父目录带粘滞位时只有目录属主或超级用户可删除。删除后清除
 * 父目录中的目录项，父目录链接数减 1，被删目录链接数清 0。
 *
 * Return: 成功返回 0；路径无效返回 -ENOENT，权限不足返回 -EPERM，
 * 非目录返回 -ENOTDIR，目录非空返回 -ENOTEMPTY。
 */
int sys_rmdir(const char * name)
{
	const char * basename;
	int namelen;
	struct m_inode * dir, * inode;
	struct buffer_head * bh;
	struct dir_entry * de;

	if (!suser())
		return -EPERM;
	if (!(dir = dir_namei(name,&namelen,&basename)))
		return -ENOENT;
	if (!namelen) {
		iput(dir);
		return -ENOENT;
	}
	if (!permission(dir,MAY_WRITE)) {
		iput(dir);
		return -EPERM;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		return -ENOENT;
	}
	if (!(inode = iget(dir->i_dev, de->inode))) {
		iput(dir);
		brelse(bh);
		return -EPERM;
	}
	if ((dir->i_mode & S_ISVTX) && current->euid &&
	    inode->i_uid != current->euid) {
		/* 父目录带粘滞位时，非属主用户不能删除 */
		iput(dir);
		iput(inode);
		brelse(bh);
		return -EPERM;
	}
	if (inode->i_dev != dir->i_dev || inode->i_count>1) {
		/* 不允许删除挂载点或仍被使用的目录 */
		iput(dir);
		iput(inode);
		brelse(bh);
		return -EPERM;
	}
	if (inode == dir) {	/* we may not delete ".", but "../dir" is ok */
		/* 不能删除 "."，但 "../dir" 这种形式是允许的 */
		iput(inode);
		iput(dir);
		brelse(bh);
		return -EPERM;
	}
	if (!S_ISDIR(inode->i_mode)) {
		iput(inode);
		iput(dir);
		brelse(bh);
		return -ENOTDIR;
	}
	if (!empty_dir(inode)) {
		iput(inode);
		iput(dir);
		brelse(bh);
		return -ENOTEMPTY;
	}
	if (inode->i_nlinks != 2)
		printk("empty directory has nlink!=2 (%d)",inode->i_nlinks);
	de->inode = 0;			/* 清除父目录中的目录项 */
	bh->b_dirt = 1;
	brelse(bh);
	inode->i_nlinks=0;		/* 标记被删目录已无链接 */
	inode->i_dirt=1;
	dir->i_nlinks--;
	dir->i_ctime = dir->i_mtime = CURRENT_TIME;
	dir->i_dirt=1;
	iput(dir);
	iput(inode);
	return 0;
}

/**
 * sys_unlink - 删除文件的目录项（硬链接）
 * @name: 文件路径名
 *
 * 删除指定路径名对应的目录项；目录带粘滞位时只有文件属主、目录属主或超级用户
 * 可删除。不允许用 unlink 删除目录。目录项清空后文件链接数减 1，减到 0 时由
 * iput() 真正释放文件。
 *
 * Return: 成功返回 0；路径无效返回 -ENOENT，权限不足返回 -EPERM。
 */
int sys_unlink(const char * name)
{
	const char * basename;
	int namelen;
	struct m_inode * dir, * inode;
	struct buffer_head * bh;
	struct dir_entry * de;

	if (!(dir = dir_namei(name,&namelen,&basename)))
		return -ENOENT;
	if (!namelen) {
		iput(dir);
		return -ENOENT;
	}
	if (!permission(dir,MAY_WRITE)) {
		iput(dir);
		return -EPERM;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		return -ENOENT;
	}
	if (!(inode = iget(dir->i_dev, de->inode))) {
		iput(dir);
		brelse(bh);
		return -ENOENT;
	}
	if ((dir->i_mode & S_ISVTX) && !suser() &&
	    current->euid != inode->i_uid &&
	    current->euid != dir->i_uid) {
		/* 粘滞位目录中，非属主用户不能删除别人的文件 */
		iput(dir);
		iput(inode);
		brelse(bh);
		return -EPERM;
	}
	if (S_ISDIR(inode->i_mode)) {
		/* 目录不能用 unlink 删除，应使用 rmdir */
		iput(inode);
		iput(dir);
		brelse(bh);
		return -EPERM;
	}
	if (!inode->i_nlinks) {
		printk("Deleting nonexistent file (%04x:%d), %d\n",
			inode->i_dev,inode->i_num,inode->i_nlinks);
		inode->i_nlinks=1;
	}
	de->inode = 0;
	bh->b_dirt = 1;
	brelse(bh);
	inode->i_nlinks--;
	inode->i_dirt = 1;
	inode->i_ctime = CURRENT_TIME;
	iput(inode);			/* 链接数为 0 时由 iput() 释放文件 */
	iput(dir);
	return 0;
}

/**
 * sys_link - 为文件建立硬链接
 * @oldname: 已存在文件的路径名
 * @newname: 新链接的路径名
 *
 * 为 oldname 指向的文件在 newname 上新增一个目录项。不允许对目录建链接，
 * 也不允许跨文件系统（设备）链接；成功后文件链接数加 1 并更新 ctime。
 *
 * Return: 成功返回 0；原文件不存在返回 -ENOENT，对目录建链接或新名字无效
 * 返回 -EPERM，跨设备返回 -EXDEV，权限不足返回 -EACCES，名字已存在返回 -EEXIST，
 * 无空间返回 -ENOSPC。
 */
int sys_link(const char * oldname, const char * newname)
{
	struct dir_entry * de;
	struct m_inode * oldinode, * dir;
	struct buffer_head * bh;
	const char * basename;
	int namelen;

	oldinode=namei(oldname);
	if (!oldinode)
		return -ENOENT;
	if (S_ISDIR(oldinode->i_mode)) {
		iput(oldinode);
		return -EPERM;		/* 不允许给目录建立硬链接 */
	}
	dir = dir_namei(newname,&namelen,&basename);
	if (!dir) {
		iput(oldinode);
		return -EACCES;
	}
	if (!namelen) {
		iput(oldinode);
		iput(dir);
		return -EPERM;
	}
	if (dir->i_dev != oldinode->i_dev) {
		/* 硬链接不能跨文件系统（设备） */
		iput(dir);
		iput(oldinode);
		return -EXDEV;
	}
	if (!permission(dir,MAY_WRITE)) {
		iput(dir);
		iput(oldinode);
		return -EACCES;
	}
	bh = find_entry(&dir,basename,namelen,&de);
	if (bh) {
		brelse(bh);
		iput(dir);
		iput(oldinode);
		return -EEXIST;		/* 新名字已被占用 */
	}
	bh = add_entry(dir,basename,namelen,&de);
	if (!bh) {
		iput(dir);
		iput(oldinode);
		return -ENOSPC;
	}
	de->inode = oldinode->i_num;
	bh->b_dirt = 1;
	brelse(bh);
	iput(dir);
	oldinode->i_nlinks++;		/* 新目录项使链接数加 1 */
	oldinode->i_ctime = CURRENT_TIME;
	oldinode->i_dirt = 1;
	iput(oldinode);
	return 0;
}
