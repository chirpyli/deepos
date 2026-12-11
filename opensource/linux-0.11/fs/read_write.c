/*
 *  linux/fs/read_write.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 文件读写系统调用：read()、write() 和 lseek()。
 *
 * read()/write() 先检查参数的有效性，再根据文件 i 节点中记录的文件类型
 * 分派给不同的底层函数处理：
 *   - 管道文件：调用 pipe.c 中的 read_pipe()/write_pipe()；
 *   - 字符设备：调用 char_dev.c 中的 rw_char()；
 *   - 块设备：调用 block_dev.c 中的 block_read()/block_write()；
 *   - 目录文件和普通文件：调用 file_dev.c 中的 file_read()/file_write()。
 * 因此本文件是这 4 个文件中函数的统一上层入口。
 *
 * lseek() 用于设置文件读写指针，它只修改文件结构中的 f_pos，
 * 不涉及具体的设备操作；对不能定位的文件（如管道）返回错误。
 */

#include <sys/stat.h>
#include <errno.h>
#include <sys/types.h>

#include <linux/kernel.h>
#include <linux/sched.h>
#include <asm/segment.h>

/* 以下为各底层读写函数的声明，分别实现在其他文件中 */
extern int rw_char(int rw,int dev, char * buf, int count, off_t * pos);
extern int read_pipe(struct m_inode * inode, char * buf, int count);
extern int write_pipe(struct m_inode * inode, char * buf, int count);
extern int block_read(int dev, off_t * pos, char * buf, int count);
extern int block_write(int dev, off_t * pos, char * buf, int count);
extern int file_read(struct m_inode * inode, struct file * filp,
		char * buf, int count);
extern int file_write(struct m_inode * inode, struct file * filp,
		char * buf, int count);

/**
 * sys_lseek - 重定位文件读写指针
 * @fd: 文件句柄
 * @offset: 位移量
 * @origin: 位移起点，SEEK_SET(0) 从文件开头、SEEK_CUR(1) 从当前位置、
 *          SEEK_END(2) 从文件末尾计算
 *
 * 先检查句柄有效且设备可定位，管道文件不可定位。按 origin 计算新的 f_pos，
 * 并拒绝计算出负值的请求。
 *
 * Return: 成功返回新的读写指针位置；句柄无效或设备不可定位返回 -EBADF，
 * 管道文件返回 -ESPIPE，origin 非法或结果越界返回 -EINVAL。
 */
int sys_lseek(unsigned int fd,off_t offset, int origin)
{
	struct file * file;
	int tmp;

	if (fd >= NR_OPEN || !(file=current->filp[fd]) || !(file->f_inode)
	   || !IS_SEEKABLE(MAJOR(file->f_inode->i_dev)))
		return -EBADF;		/* 句柄无效或设备不可定位 */
	if (file->f_inode->i_pipe)
		return -ESPIPE;		/* 管道文件不能定位 */
	switch (origin) {
		case 0:
			if (offset<0) return -EINVAL;
			file->f_pos=offset;	/* 从文件开头定位 */
			break;
		case 1:
			if (file->f_pos+offset<0) return -EINVAL;
			file->f_pos += offset;	/* 从当前位置定位 */
			break;
		case 2:
			if ((tmp=file->f_inode->i_size+offset) < 0)
				return -EINVAL;
			file->f_pos = tmp;	/* 从文件末尾定位 */
			break;
		default:
			return -EINVAL;
	}
	return file->f_pos;
}

/**
 * sys_read - 读文件系统调用
 * @fd: 文件句柄
 * @buf: 用户空间缓冲区
 * @count: 要读取的字节数
 *
 * 校验参数后按 i 节点的文件类型分派：管道用 read_pipe()、字符设备用 rw_char()、
 * 块设备用 block_read()、目录和普通文件用 file_read()；读普通文件时不允许越过文件末尾。
 *
 * Return: 成功返回实际读取的字节数；参数无效或文件类型不支持返回 -EINVAL，
 * 管道无写权限返回 -EIO。
 */
int sys_read(unsigned int fd,char * buf,int count)
{
	struct file * file;
	struct m_inode * inode;

	if (fd>=NR_OPEN || count<0 || !(file=current->filp[fd]))
		return -EINVAL;
	if (!count)
		return 0;
	verify_area(buf,count);		/* 确认用户缓冲区区域可写 */
	inode = file->f_inode;
	if (inode->i_pipe)
		return (file->f_mode&1)?read_pipe(inode,buf,count):-EIO;
	if (S_ISCHR(inode->i_mode))
		return rw_char(READ,inode->i_zone[0],buf,count,&file->f_pos);
	if (S_ISBLK(inode->i_mode))
		return block_read(inode->i_zone[0],&file->f_pos,buf,count);
	if (S_ISDIR(inode->i_mode) || S_ISREG(inode->i_mode)) {
		/* 目录和普通文件都按普通文件读取，但不能越过文件末尾 */
		if (count+file->f_pos > inode->i_size)
			count = inode->i_size - file->f_pos;
		if (count<=0)
			return 0;
		return file_read(inode,file,buf,count);
	}
	printk("(Read)inode->i_mode=%06o\n\r",inode->i_mode);
	return -EINVAL;
}

/**
 * sys_write - 写文件系统调用
 * @fd: 文件句柄
 * @buf: 用户空间缓冲区
 * @count: 要写入的字节数
 *
 * 校验参数后按 i 节点的文件类型分派：管道用 write_pipe()、字符设备用 rw_char()、
 * 块设备用 block_write()、普通文件用 file_write()。
 *
 * Return: 成功返回实际写入的字节数；参数无效或文件类型不支持返回 -EINVAL，
 * 管道无读权限返回 -EIO。
 */
int sys_write(unsigned int fd,char * buf,int count)
{
	struct file * file;
	struct m_inode * inode;
	
	if (fd>=NR_OPEN || count <0 || !(file=current->filp[fd]))
		return -EINVAL;
	if (!count)
		return 0;
	inode=file->f_inode;
	if (inode->i_pipe)
		return (file->f_mode&2)?write_pipe(inode,buf,count):-EIO;
	if (S_ISCHR(inode->i_mode))
		return rw_char(WRITE,inode->i_zone[0],buf,count,&file->f_pos);
	if (S_ISBLK(inode->i_mode))
		return block_write(inode->i_zone[0],&file->f_pos,buf,count);
	if (S_ISREG(inode->i_mode))
		return file_write(inode,file,buf,count);
	printk("(Write)inode->i_mode=%06o\n\r",inode->i_mode);
	return -EINVAL;
}
