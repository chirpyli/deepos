/*
 * a.out 目标文件格式头文件。
 *
 * 在 Linux 内核中，a.out.h 用于定义被加载的可执行文件结构，主要用于程序加载器 fs/exec.c。
 * 该文件不属于标准 C 库，是内核专用头文件；由于与标准库头文件名没有冲突，一般也可放在
 * /usr/include 目录下供相关程序使用。
 * 本文件定义了目标文件的 a.out（Assembler Output）格式，Linux 0.11 中的 .o 目标文件
 * 和可执行文件均采用这种格式。
 *
 * 文件可分为三部分：
 *   1. 目标文件执行头结构 exec 及相关宏（N_MAGIC、N_TXTOFF 等）；
 *   2. 符号表项结构 nlist 及符号类型宏；
 *   3. 重定位表项结构 relocation_info。
 */
#ifndef _A_OUT_H
#define _A_OUT_H

#define __GNU_EXEC_MACROS__

/* 目标文件执行头结构（a.out 头部），位于文件最开始处 */
struct exec {
  unsigned long a_magic;	/* Use macros N_MAGIC, etc for access */ // 执行文件魔数，用 N_MAGIC 等宏访问
  unsigned a_text;		/* length of text, in bytes */ // 代码段长度（字节数）
  unsigned a_data;		/* length of data, in bytes */ // 数据段长度（字节数）
  unsigned a_bss;		/* length of uninitialized data area for file, in bytes */ // 文件中未初始化数据区（bss）长度（字节数）
  unsigned a_syms;		/* length of symbol table data in file, in bytes */ // 文件中符号表长度（字节数）
  unsigned a_entry;		/* start address */ // 程序执行起始地址
  unsigned a_trsize;		/* length of relocation info for text, in bytes */ // 代码段重定位信息长度（字节数）
  unsigned a_drsize;		/* length of relocation info for data, in bytes */ // 数据段重定位信息长度（字节数）
};

/* 取执行文件的魔数 */
#ifndef N_MAGIC
#define N_MAGIC(exec) ((exec).a_magic)
#endif

/* 三种 a.out 文件类型的魔数 */
#ifndef OMAGIC
/* Code indicating object file or impure executable.  */
#define OMAGIC 0407 // 目标文件或非纯可执行文件（代码与数据紧接）
/* Code indicating pure executable.  */
#define NMAGIC 0410 // 纯可执行文件（代码段只读）
/* Code indicating demand-paged executable.  */
#define ZMAGIC 0413 // 请求分页可执行文件（Linux 0.11 常用）
#endif /* not OMAGIC */

/* 判断魔数是否非法：既不是 OMAGIC、NMAGIC，也不是 ZMAGIC */
#ifndef N_BADMAG
#define N_BADMAG(x)					\
 (N_MAGIC(x) != OMAGIC && N_MAGIC(x) != NMAGIC		\
  && N_MAGIC(x) != ZMAGIC)
#endif

#define _N_BADMAG(x)					\
 (N_MAGIC(x) != OMAGIC && N_MAGIC(x) != NMAGIC		\
  && N_MAGIC(x) != ZMAGIC)

/* 段边界对齐时，头部所占的空隙大小 */
#define _N_HDROFF(x) (SEGMENT_SIZE - sizeof (struct exec))

/* 代码段在文件中的起始偏移：ZMAGIC 文件头部占到段边界，其余緊跟执行头 */
#ifndef N_TXTOFF
#define N_TXTOFF(x) \
 (N_MAGIC(x) == ZMAGIC ? _N_HDROFF((x)) + sizeof (struct exec) : sizeof (struct exec))
#endif

/* 数据段在文件中的起始偏移 = 代码段偏移 + 代码段长度 */
#ifndef N_DATOFF
#define N_DATOFF(x) (N_TXTOFF(x) + (x).a_text)
#endif

/* 代码段重定位信息在文件中的偏移 */
#ifndef N_TRELOFF
#define N_TRELOFF(x) (N_DATOFF(x) + (x).a_data)
#endif

/* 数据段重定位信息在文件中的偏移 */
#ifndef N_DRELOFF
#define N_DRELOFF(x) (N_TRELOFF(x) + (x).a_trsize)
#endif

/* 符号表在文件中的偏移 */
#ifndef N_SYMOFF
#define N_SYMOFF(x) (N_DRELOFF(x) + (x).a_drsize)
#endif

/* 字符串表在文件中的偏移（位于符号表之后） */
#ifndef N_STROFF
#define N_STROFF(x) (N_SYMOFF(x) + (x).a_syms)
#endif

/* Address of text segment in memory after it is loaded.  */
/* 代码段装入内存后的地址（Linux 0.11 中固定为 0） */
#ifndef N_TXTADDR
#define N_TXTADDR(x) 0
#endif

/* Address of data segment in memory after it is loaded.
   Note that it is up to you to define SEGMENT_SIZE
   on machines not listed here.  */
/* 数据段装入内存后的地址。注意：对未列出的机器需要自行定义 SEGMENT_SIZE */
#if defined(vax) || defined(hp300) || defined(pyr)
#define SEGMENT_SIZE PAGE_SIZE
#endif
#ifdef	hp300
#define	PAGE_SIZE	4096
#endif
#ifdef	sony
#define	SEGMENT_SIZE	0x2000
#endif	/* Sony.  */
#ifdef is68k
#define SEGMENT_SIZE 0x20000
#endif
#if defined(m68k) && defined(PORTAR)
#define PAGE_SIZE 0x400
#define SEGMENT_SIZE PAGE_SIZE
#endif

#define PAGE_SIZE 4096        // 内存页面大小 4K
#define SEGMENT_SIZE 1024     // 段大小 1K

/* 把 x 向上取整到 SEGMENT_SIZE 的整数倍 */
#define _N_SEGMENT_ROUND(x) (((x) + SEGMENT_SIZE - 1) & ~(SEGMENT_SIZE - 1))

/* 代码段在内存中的结束地址 = 代码段起始地址 + 代码段长度 */
#define _N_TXTENDADDR(x) (N_TXTADDR(x)+(x).a_text)

/* 数据段在内存中的地址：OMAGIC 文件紧接代码段，否则按段边界对齐 */
#ifndef N_DATADDR
#define N_DATADDR(x) \
    (N_MAGIC(x)==OMAGIC? (_N_TXTENDADDR(x)) \
     : (_N_SEGMENT_ROUND (_N_TXTENDADDR(x))))
#endif

/* Address of bss segment in memory after it is loaded.  */
/* bss 段在内存中的地址 = 数据段地址 + 数据段长度 */
#ifndef N_BSSADDR
#define N_BSSADDR(x) (N_DATADDR(x) + (x).a_data)
#endif

/* 符号表项结构 nlist：描述目标文件符号表中的一个符号 */
#ifndef N_NLIST_DECLARED
struct nlist {
  union {
    char *n_name;          // 符号名（在文件中实际为字符串表中的索引）
    struct nlist *n_next;  // 指向下一个符号
    long n_strx;           // 符号名在字符串表中的索引
  } n_un;
  unsigned char n_type;    // 符号类型
  char n_other;            // 其他信息
  short n_desc;            // 描述信息
  unsigned long n_value;   // 符号的值（地址）
};
#endif

/* 符号类型取值 */
#ifndef N_UNDF
#define N_UNDF 0  // 未定义符号
#endif
#ifndef N_ABS
#define N_ABS 2   // 绝对符号
#endif
#ifndef N_TEXT
#define N_TEXT 4  // 代码段符号
#endif
#ifndef N_DATA
#define N_DATA 6  // 数据段符号
#endif
#ifndef N_BSS
#define N_BSS 8   // bss 段符号
#endif
#ifndef N_COMM
#define N_COMM 18 // 公共符号
#endif
#ifndef N_FN
#define N_FN 15   // 文件名符号
#endif

/* 符号类型的标志位 */
#ifndef N_EXT
#define N_EXT 1   // 外部符号标志
#endif
#ifndef N_TYPE
#define N_TYPE 036  // 类型屏蔽码
#endif
#ifndef N_STAB
#define N_STAB 0340 // 符号调试信息屏蔽码
#endif

/* 下列类型表明一个符号被定义为对另一个符号的间接引用。
   另一个符号紧跟在该符号之后，表现为一个未定义引用。
   这种间接引用是不对称的：另一个符号的值可用来满足对本符号的引用，反之则不行。
   如果另一个符号没有定义，则会搜索函数库以寻找其定义。 */
#define N_INDR 0xa

/* 下列符号引用集合（set）中的元素。所有同名 N_SET[ATDB] 符号构成一个集合。
   集合空间分配在代码段中，每个元素的值存入该空间的一个字中，
   该空间的第一个字存放集合的长度（元素个数）。
   集合的地址被做成一个 N_SETV 符号，其名字与集合名相同，
   该符号类似 N_DATA 全局符号，可满足未定义的外部引用。 */

/* 以下是作为链接器 LD 输入的 .o 文件中出现的符号 */
#define	N_SETA	0x14		/* Absolute set element symbol */ // 绝对集合元素符号
#define	N_SETT	0x16		/* Text set element symbol */    // 代码段集合元素符号
#define	N_SETD	0x18		/* Data set element symbol */    // 数据段集合元素符号
#define	N_SETB	0x1A		/* Bss set element symbol */     // bss 段集合元素符号

/* 以下是链接器 LD 的输出 */
#define N_SETV	0x1C		/* Pointer to set vector in data area.  */ // 指向数据区中集合向量的指针

#ifndef N_RELOCATION_INFO_DECLARED

/* 重定位信息结构：描述一项需要进行的重定位操作。
   文件的代码重定位段是这些结构组成的数组，全部作用于代码段；
   类似地，数据重定位段作用于数据段。 */
struct relocation_info
{
  /* Address (within segment) to be relocated.  */
  int r_address;               // 需要重定位的地址（段内偏移）
  /* The meaning of r_symbolnum depends on r_extern.  */
  unsigned int r_symbolnum:24; // 符号索引或段类型，含义取决于 r_extern
  /* Nonzero means value is a pc-relative offset
     and it should be relocated for changes in its own address
     as well as for changes in the symbol or section specified.  */
  unsigned int r_pcrel:1;      // 非 0 表示是相对 PC 的偏移，需随自身地址变化一起重定位
  /* Length (as exponent of 2) of the field to be relocated.
     Thus, a value of 2 indicates 1<<2 bytes.  */
  unsigned int r_length:2;     // 被重定位字段的长度（以 2 的幂表示，2 表示 4 字节）
  /* 1 => relocate with value of symbol.
          r_symbolnum is the index of the symbol
	  in file's the symbol table.
     0 => relocate with the address of a segment.
          r_symbolnum is N_TEXT, N_DATA, N_BSS or N_ABS
	  (the N_EXT bit may be set also, but signifies nothing).  */
  unsigned int r_extern:1;     // 1 表示用符号值重定位（r_symbolnum 为符号表索引）；0 表示用段地址重定位
  /* Four bits that aren't used, but when writing an object file
     it is desirable to clear them.  */
  unsigned int r_pad:4;        // 未使用的 4 位，写目标文件时最好清零
};
#endif /* no N_RELOCATION_INFO_DECLARED.  */


#endif /* __A_OUT_GNU_H__ */
