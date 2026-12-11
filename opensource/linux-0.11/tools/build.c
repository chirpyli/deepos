/*
 *  linux/tools/build.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 * 本文件由三个不同的文件构建一个磁盘映像（disk-image）：
 *
 * - bootsect：最多 510 字节的 8086 机器码，用于加载其余部分
 * - setup：最多 4 个扇区的 8086 机器码，用于设置系统参数
 * - system：实际系统的 80386 代码
 *
 * 本程序会检查所有文件的类型是否正确，然后仅将结果写入 stdout，
 * 同时去掉文件头（header）并填充（padding）到合适的长度。
 * 它还会将一些系统数据写入 stderr。
 */

/*
 * tytso 的修改：允许指定根设备（root device）
 */

/*
 * 构建内核镜像：
 * 512 字节 bootsect
 * + setup（最多 4 个扇区）
 * + system（真正的 80386 内核代码）
 * = Image

 * 把bootsect、setup、system三个带可执行文件头的产物，校验、去头、补齐并按固定布局
 * 拼成一个可直接写入启动设备的原始镜像 Image，同时把根设备号写入引导扇区。
 * 它解决的是“链接器产物不能直接启动”的问题

 # 构建关系：
 # bootsect.s --as86/ld86--> bootsect ─┐
 # setup.s    --as86/ld86--> setup    ─┼--> tools/build --> Image
 # kernel etc --gcc/ld-----> system   ─┘

输出Image布局：
偏移        内容                        大小
0x0000      bootsect                    512 字节
0x0200      setup                       4 × 512 = 2048 字节
0x0A00      system                      内核代码，长度不固定

*/
#include <stdio.h>	/* fprintf */
#include <string.h>
#include <stdlib.h>	/* contains exit */
#include <sys/types.h>	/* unistd.h needs this */
#include <sys/stat.h>
#include <linux/fs.h>
#include <unistd.h>	/* contains read/write */
#include <fcntl.h>

#define MINIX_HEADER 32
#define GCC_HEADER 1024

#define SYS_SIZE 0x2000

#define DEFAULT_MAJOR_ROOT 3
#define DEFAULT_MINOR_ROOT 6

/* max nr of sectors of setup: don't change unless you also change
 * bootsect etc */
#define SETUP_SECTS 4

#define STRINGIFY(x) #x

/**
 * die - 打印错误信息并终止构建程序
 * @str: 要输出到 stderr 的错误信息
 *
 * 把 str 写到 stderr 后调用 exit(1) 结束程序。
 */
void die(char * str)
{
	fprintf(stderr,"%s\n",str);
	exit(1);
}

/**
 * usage - 输出命令行用法并终止
 *
 * 通过 die() 输出 build 的命令行用法并以非零状态退出。
 */
void usage(void)
{
	die("Usage: build bootsect setup system [rootdev] [> image]");
}

/**
 * main - 构建可启动的磁盘映像 Image
 * @argc: 命令行参数个数，必须为 4 或 5
 * @argv: 参数数组，依次为 bootsect、setup、system 和可选的根设备
 *
 * 校验三个输入文件的可执行文件头，把根设备号写入 bootsect 的 508/509 字节，
 * 去掉文件头后依次输出 bootsect（512 字节）、setup（最多 4 个扇区）和 system 到 stdout；
 * 若提供根设备参数，则从设备文件或 FLOPPY 解析主/次设备号并校验合法性，setup 不足部分补零。
 *
 * Return: 构建成功返回 0；任一步骤失败时通过 die() 以状态 1 退出。
 */
int main(int argc, char ** argv)
{
	int i,c,id;
	char buf[1024];
	char major_root, minor_root;
	struct stat sb;

	if ((argc != 4) && (argc != 5))
		usage();
	if (argc == 5) {
		if (strcmp(argv[4], "FLOPPY")) {
			if (stat(argv[4], &sb)) {
				perror(argv[4]);
				die("Couldn't stat root device.");
			}
			major_root = MAJOR(sb.st_rdev);
			minor_root = MINOR(sb.st_rdev);
		} else {
			major_root = 0;
			minor_root = 0;
		}
	} else {
		major_root = DEFAULT_MAJOR_ROOT;
		minor_root = DEFAULT_MINOR_ROOT;
	}
	fprintf(stderr, "Root device is (%d, %d)\n", major_root, minor_root);
	if ((major_root != 2) && (major_root != 3) &&
	    (major_root != 0)) {
		fprintf(stderr, "Illegal root device (major = %d)\n",
			major_root);
		die("Bad root device --- major #");
	}
	for (i=0;i<sizeof buf; i++) buf[i]=0;
	if ((id=open(argv[1],O_RDONLY,0))<0)
		die("Unable to open 'boot'");
	if (read(id,buf,MINIX_HEADER) != MINIX_HEADER)
		die("Unable to read header of 'boot'");
	if (((long *) buf)[0]!=0x04100301)
		die("Non-Minix header of 'boot'");
	if (((long *) buf)[1]!=MINIX_HEADER)
		die("Non-Minix header of 'boot'");
	if (((long *) buf)[3]!=0)
		die("Illegal data segment in 'boot'");
	if (((long *) buf)[4]!=0)
		die("Illegal bss in 'boot'");
	if (((long *) buf)[5] != 0)
		die("Non-Minix header of 'boot'");
	if (((long *) buf)[7] != 0)
		die("Illegal symbol table in 'boot'");
	i=read(id,buf,sizeof buf);
	fprintf(stderr,"Boot sector %d bytes.\n",i);
	if (i != 512)
		die("Boot block must be exactly 512 bytes");
	if ((*(unsigned short *)(buf+510)) != 0xAA55)
		die("Boot block hasn't got boot flag (0xAA55)");
	buf[508] = (char) minor_root;
	buf[509] = (char) major_root;	
	i=write(1,buf,512);
	if (i!=512)
		die("Write call failed");
	close (id);
	
	if ((id=open(argv[2],O_RDONLY,0))<0)
		die("Unable to open 'setup'");
	if (read(id,buf,MINIX_HEADER) != MINIX_HEADER)
		die("Unable to read header of 'setup'");
	if (((long *) buf)[0]!=0x04100301)
		die("Non-Minix header of 'setup'");
	if (((long *) buf)[1]!=MINIX_HEADER)
		die("Non-Minix header of 'setup'");
	if (((long *) buf)[3]!=0)
		die("Illegal data segment in 'setup'");
	if (((long *) buf)[4]!=0)
		die("Illegal bss in 'setup'");
	if (((long *) buf)[5] != 0)
		die("Non-Minix header of 'setup'");
	if (((long *) buf)[7] != 0)
		die("Illegal symbol table in 'setup'");
	for (i=0 ; (c=read(id,buf,sizeof buf))>0 ; i+=c )
		if (write(1,buf,c)!=c)
			die("Write call failed");
	close (id);
	if (i > SETUP_SECTS*512)
		die("Setup exceeds " STRINGIFY(SETUP_SECTS)
			" sectors - rewrite build/boot/setup");
	fprintf(stderr,"Setup is %d bytes.\n",i);
	for (c=0 ; c<sizeof(buf) ; c++)
		buf[c] = '\0';
	while (i<SETUP_SECTS*512) {
		c = SETUP_SECTS*512-i;
		if (c > sizeof(buf))
			c = sizeof(buf);
		if (write(1,buf,c) != c)
			die("Write call failed");
		i += c;
	}
	
	if ((id=open(argv[3],O_RDONLY,0))<0)
		die("Unable to open 'system'");
	if (read(id,buf,GCC_HEADER) != GCC_HEADER)
		die("Unable to read header of 'system'");
	if (((long *) buf)[5] != 0)
		die("Non-GCC header of 'system'");
	for (i=0 ; (c=read(id,buf,sizeof buf))>0 ; i+=c )
		if (write(1,buf,c)!=c)
			die("Write call failed");
	close(id);
	fprintf(stderr,"System is %d bytes.\n",i);
	if (i > SYS_SIZE*16)
		die("System is too big");
	return(0);
}
