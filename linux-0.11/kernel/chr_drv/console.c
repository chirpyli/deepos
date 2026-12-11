/*
 *  linux/kernel/console.c
 *
 *  (C) 1991  Linus Torvalds
 */

/*
 *	console.c
 *
 * This module implements the console io functions
 *	'void con_init(void)'
 *	'void con_write(struct tty_queue * queue)'
 * Hopefully this will be a rather complete VT102 implementation.
 *
 * Beeping thanks to John T Kohl.
 */

/*
 * 中文：本模块实现控制台的输入输出函数 con_init() 和 con_write()。
 * con_write() 会被 tty 的写操作调用，从写缓冲队列 write_q 中逐个字符取出普通字符
 * 或转义序列，按字符性质分别处理：直接写入显存、换行/回车/退格、响铃，或者解释
 * ESC[... 控制序列完成光标移动、滚屏、清屏、插入/删除字符和行列等操作。
 * 这里实现的是 VT102 终端功能的一个子集，本地控制台使用 TERM=console 即可。
 * 蜂鸣器发声功能由 John T Kohl 提供。
 */

/*
 *  NOTE!!! We sometimes disable and enable interrupts for a short while
 * (to put a word in video IO), but this will work even for keyboard
 * interrupts. We know interrupts aren't enabled when getting a keyboard
 * interrupt, as we use trap-gates. Hopefully all is well.
 */

/*
 * 中文：向显存写入一个字时会短暂关中断再开中断。键盘中断使用陷阱门，
 * 进入中断处理时中断已经被关闭，所以这种短暂的关中断不会影响键盘输入。
 */

/*
 * Code to check for different video-cards mostly by Galen Hunt,
 * <g-hunt@ee.utah.edu>
 */

#include <linux/sched.h>
#include <linux/tty.h>
#include <asm/io.h>
#include <asm/system.h>

/*
 * These are set up by the setup-routine at boot-time:
 */

/* 中文：以下参数由 setup.s 在启动时检测并保存在 0x90000 开始的位置，
 * 这里直接从该处读取，用于确定当前显示模式。 */

#define ORIG_X			(*(unsigned char *)0x90000)
#define ORIG_Y			(*(unsigned char *)0x90001)
#define ORIG_VIDEO_PAGE		(*(unsigned short *)0x90004)
#define ORIG_VIDEO_MODE		((*(unsigned short *)0x90006) & 0xff)
#define ORIG_VIDEO_COLS 	(((*(unsigned short *)0x90006) & 0xff00) >> 8)
#define ORIG_VIDEO_LINES	(25)
#define ORIG_VIDEO_EGA_AX	(*(unsigned short *)0x90008)
#define ORIG_VIDEO_EGA_BX	(*(unsigned short *)0x9000a)
#define ORIG_VIDEO_EGA_CX	(*(unsigned short *)0x9000c)

#define VIDEO_TYPE_MDA		0x10	/* Monochrome Text Display	*/
#define VIDEO_TYPE_CGA		0x11	/* CGA Display 			*/
#define VIDEO_TYPE_EGAM		0x20	/* EGA/VGA in Monochrome Mode	*/
#define VIDEO_TYPE_EGAC		0x21	/* EGA/VGA in Color Mode	*/

/* 中文：一条转义序列中允许保存的最大参数个数。 */
#define NPAR 16

/* 中文：键盘中断处理程序，实现于 keyboard.S。 */
extern void keyboard_interrupt(void);

/* 中文：以下全局变量保存 setup.s 检测出的显示参数。 */
static unsigned char	video_type;		/* Type of display being used	*/
static unsigned long	video_num_columns;	/* Number of text columns	*/
static unsigned long	video_size_row;		/* Bytes per row		*/
static unsigned long	video_num_lines;	/* Number of test lines		*/
static unsigned char	video_page;		/* Initial video page		*/
static unsigned long	video_mem_start;	/* Start of video RAM		*/
static unsigned long	video_mem_end;		/* End of video RAM (sort of)	*/
static unsigned short	video_port_reg;		/* Video register select port	*/
static unsigned short	video_port_val;		/* Video register value port	*/
static unsigned short	video_erase_char;	/* Char+Attrib to erase with	*/

/* 中文：以下变量用于屏幕滚动和光标定位。origin 是当前显示起始地址，scr_end 是屏幕内容
 * 在显存中的结束地址；pos 是当前光标对应的显存地址，x、y 是光标的列、行坐标；
 * top、bottom 是可滚动区域的上下边界；state 记录转义序列解析状态，par[] 保存 CSI 参数，
 * attr 是当前字符属性（0x07 表示黑底白字）。 */
static unsigned long	origin;		/* Used for EGA/VGA fast scroll	*/
static unsigned long	scr_end;	/* Used for EGA/VGA fast scroll	*/
static unsigned long	pos;
static unsigned long	x,y;
static unsigned long	top,bottom;
static unsigned long	state=0;
static unsigned long	npar,par[NPAR];
static unsigned long	ques=0;
static unsigned char	attr=0x07;

static void sysbeep(void);

/*
 * this is what the terminal answers to a ESC-Z or csi0c
 * query (= vt100 response).
 */
#define RESPONSE "\033[?1;2c"

/* NOTE! gotoxy thinks x==video_num_columns is ok */
/**
 * gotoxy - 更新光标坐标并计算显存地址
 * @new_x: 新的列坐标
 * @new_y: 新的行坐标
 *
 * 更新光标坐标 x、y，并据此计算光标在显存中的地址 pos。x 允许等于列数
 * （表示光标位于行尾）；超出屏幕范围的坐标会被忽略。
 */
static inline void gotoxy(unsigned int new_x,unsigned int new_y)
{
	if (new_x > video_num_columns || new_y >= video_num_lines)
		return;
	x=new_x;
	y=new_y;
	pos=origin + y*video_size_row + (x<<1);
}

/**
 * set_origin - 设置 EGA/VGA 显示起始地址
 *
 * 把当前显示起始地址 origin 写入 EGA/VGA 的起始地址寄存器，使硬件从新的显存
 * 位置开始显示，这是快速滚屏的关键。
 */
static inline void set_origin(void)
{
	cli();
	outb_p(12, video_port_reg);
	outb_p(0xff&((origin-video_mem_start)>>9), video_port_val);
	outb_p(13, video_port_reg);
	outb_p(0xff&((origin-video_mem_start)>>1), video_port_val);
	sti();
}

/**
 * scrup - 屏幕上滚一行
 *
 * EGA/VGA 在全屏滚动时先只前移显示起始地址实现快速滚屏，到达显存末尾时再把
 * 屏幕内容搬到显存开头并清空新出现的末行；其他显示卡只能逐行上移内容并清空
 * 末行。top、bottom 限定参与滚动的区域。
 */
static void scrup(void)
{
	if (video_type == VIDEO_TYPE_EGAC || video_type == VIDEO_TYPE_EGAM)
	{
		/* 中文：整个屏幕都在滚动范围内，可以先只调整显示起始地址。 */
		if (!top && bottom == video_num_lines) {
			origin += video_size_row;
			pos += video_size_row;
			scr_end += video_size_row;
			/* 中文：显示起始地址已越过显存末端，回绕并把内容搬到显存开头。 */
			if (scr_end > video_mem_end) {
				__asm__("cld\n\t"
					"rep\n\t"
					"movsl\n\t"
					"movl _video_num_columns,%1\n\t"
					"rep\n\t"
					"stosw"
					::"a" (video_erase_char),
					"c" ((video_num_lines-1)*video_num_columns>>1),
					"D" (video_mem_start),
					"S" (origin)
					:"cx","di","si");
				scr_end -= origin-video_mem_start;
				pos -= origin-video_mem_start;
				origin = video_mem_start;
			} else {
				/* 中文：尚未回绕，只需把新出现的一行清成空白字符。 */
				__asm__("cld\n\t"
					"rep\n\t"
					"stosw"
					::"a" (video_erase_char),
					"c" (video_num_columns),
					"D" (scr_end-video_size_row)
					:"cx","di");
			}
			set_origin();
		} else {
			/* 中文：只滚动限定区域时，直接把该区域的内容上移一行。 */
			__asm__("cld\n\t"
				"rep\n\t"
				"movsl\n\t"
				"movl _video_num_columns,%%ecx\n\t"
				"rep\n\t"
				"stosw"
				::"a" (video_erase_char),
				"c" ((bottom-top-1)*video_num_columns>>1),
				"D" (origin+video_size_row*top),
				"S" (origin+video_size_row*(top+1))
				:"cx","di","si");
		}
	}
	else		/* Not EGA/VGA */
	{
		/* 中文：普通显示卡不做硬件起始地址调整，只能逐行复制实现上滚。 */
		__asm__("cld\n\t"
			"rep\n\t"
			"movsl\n\t"
			"movl _video_num_columns,%%ecx\n\t"
			"rep\n\t"
			"stosw"
			::"a" (video_erase_char),
			"c" ((bottom-top-1)*video_num_columns>>1),
			"D" (origin+video_size_row*top),
			"S" (origin+video_size_row*(top+1))
			:"cx","di","si");
	}
}

/**
 * scrdown - 屏幕下滚一行
 *
 * 反向（从底行向顶行）复制滚动区域内的内容，空出顶端一行并用空白属性填充；
 * EGA/VGA 与其他显示卡的处理方式相同。
 */
static void scrdown(void)
{
	if (video_type == VIDEO_TYPE_EGAC || video_type == VIDEO_TYPE_EGAM)
	{
		__asm__("std\n\t"
			"rep\n\t"
			"movsl\n\t"
			"addl $2,%%edi\n\t"	/* %edi has been decremented by 4 */
			"movl _video_num_columns,%%ecx\n\t"
			"rep\n\t"
			"stosw"
			::"a" (video_erase_char),
			"c" ((bottom-top-1)*video_num_columns>>1),
			"D" (origin+video_size_row*bottom-4),
			"S" (origin+video_size_row*(bottom-1)-4)
			:"ax","cx","di","si");
	}
	else		/* Not EGA/VGA */
	{
		__asm__("std\n\t"
			"rep\n\t"
			"movsl\n\t"
			"addl $2,%%edi\n\t"	/* %edi has been decremented by 4 */
			"movl _video_num_columns,%%ecx\n\t"
			"rep\n\t"
			"stosw"
			::"a" (video_erase_char),
			"c" ((bottom-top-1)*video_num_columns>>1),
			"D" (origin+video_size_row*bottom-4),
			"S" (origin+video_size_row*(bottom-1)-4)
			:"ax","cx","di","si");
	}
}

/**
 * lf - 换行
 *
 * 光标仍在可滚动区域内时只下移一行；到达底行时调用 scrup() 上滚。
 */
static void lf(void)
{
	if (y+1<bottom) {
		y++;
		pos += video_size_row;
		return;
	}
	scrup();
}

/**
 * ri - 反向换行
 *
 * 光标仍在可滚动区域内时只上移一行；到达顶行时调用 scrdown() 下滚。
 */
static void ri(void)
{
	if (y>top) {
		y--;
		pos -= video_size_row;
		return;
	}
	scrdown();
}

/**
 * cr - 回车
 *
 * 把光标移到当前行的第 0 列。
 */
static void cr(void)
{
	pos -= x<<1;
	x=0;
}

/**
 * del - 删除光标前一个字符
 *
 * 光标左移一格，并用空白属性覆盖原来的字符。
 */
static void del(void)
{
	if (x) {
		pos -= 2;
		x--;
		*(unsigned short *)pos = video_erase_char;
	}
}

/**
 * csi_J - 处理 ESC[J 清除显示
 * @par: 清除范围参数（0 光标到屏末，1 屏首到光标，2 整屏）
 *
 * 按参数清除屏幕的不同范围，清除时用当前空白字符属性填充显存；非法参数直接返回。
 */
static void csi_J(int par)
{
	long count __asm__("cx");
	long start __asm__("di");

	switch (par) {
		case 0:	/* erase from cursor to end of display */
			count = (scr_end-pos)>>1;
			start = pos;
			break;
		case 1:	/* erase from start to cursor */
			count = (pos-origin)>>1;
			start = origin;
			break;
		case 2: /* erase whole display */
			count = video_num_columns * video_num_lines;
			start = origin;
			break;
		default:
			return;
	}
	__asm__("cld\n\t"
		"rep\n\t"
		"stosw\n\t"
		::"c" (count),
		"D" (start),"a" (video_erase_char)
		:"cx","di");
}

/**
 * csi_K - 处理 ESC[K 清除行
 * @par: 清除范围参数（0 光标到行尾，1 行首到光标，2 整行）
 *
 * 按参数清除当前行的不同范围，清除时用空白字符属性填充；非法参数直接返回。
 */
static void csi_K(int par)
{
	long count __asm__("cx");
	long start __asm__("di");

	switch (par) {
		case 0:	/* erase from cursor to end of line */
			if (x>=video_num_columns)
				return;
			count = video_num_columns-x;
			start = pos;
			break;
		case 1:	/* erase from start of line to cursor */
			start = pos - (x<<1);
			count = (x<video_num_columns)?x:video_num_columns;
			break;
		case 2: /* erase whole line */
			start = pos - (x<<1);
			count = video_num_columns;
			break;
		default:
			return;
	}
	__asm__("cld\n\t"
		"rep\n\t"
		"stosw\n\t"
		::"c" (count),
		"D" (start),"a" (video_erase_char)
		:"cx","di");
}

/**
 * csi_m - 处理 ESC[m（SGR）设置字符属性
 *
 * 按 par[] 中的参数改变当前字符属性 attr，例如正常、加亮或反显；这些属性会
 * 随字符一起写入显存。
 */
void csi_m(void)
{
	int i;

	for (i=0;i<=npar;i++)
		switch (par[i]) {
			case 0:attr=0x07;break;
			case 1:attr=0x0f;break;
			case 4:attr=0x0f;break;
			case 7:attr=0x70;break;
			case 27:attr=0x07;break;
		}
}

/**
 * set_cursor - 设置 EGA/VGA 硬件光标位置
 *
 * 把当前光标显存地址 pos 写入 EGA/VGA 的光标位置寄存器。端口写入期间关中断，
 * 避免高低字节写入被打断。
 */
static inline void set_cursor(void)
{
	cli();
	outb_p(14, video_port_reg);
	outb_p(0xff&((pos-video_mem_start)>>9), video_port_val);
	outb_p(15, video_port_reg);
	outb_p(0xff&((pos-video_mem_start)>>1), video_port_val);
	sti();
}

/**
 * respond - 应答终端查询
 * @tty: 指向目标 tty_struct
 *
 * 把 RESPONSE 中的 VT100 身份串写入 tty 读队列，再调用 copy_to_cooked() 转换成
 * 规范输入。
 */
static void respond(struct tty_struct * tty)
{
	char * p = RESPONSE;

	cli();
	while (*p) {
		PUTCH(*p,tty->read_q);
		p++;
	}
	sti();
	copy_to_cooked(tty);
}

/**
 * insert_char - 在光标处插入一个空白字符
 *
 * 光标及其后的字符右移一格，最后一列被挤出。
 */
static void insert_char(void)
{
	int i=x;
	unsigned short tmp, old = video_erase_char;
	unsigned short * p = (unsigned short *) pos;

	while (i++<video_num_columns) {
		tmp=*p;
		*p=old;
		old=tmp;
		p++;
	}
}

/**
 * insert_line - 在光标所在行插入一行
 *
 * 临时把滚动范围设为当前行到屏幕末行，再下滚一行，使当前行及以下内容整体下移，
 * 当前行变为空白。
 */
static void insert_line(void)
{
	int oldtop,oldbottom;

	oldtop=top;
	oldbottom=bottom;
	top=y;
	bottom = video_num_lines;
	scrdown();
	top=oldtop;
	bottom=oldbottom;
}

/**
 * delete_char - 删除光标处字符
 *
 * 删除光标处字符，后面的字符依次左移一格，行末补上空白属性。
 */
static void delete_char(void)
{
	int i;
	unsigned short * p = (unsigned short *) pos;

	if (x>=video_num_columns)
		return;
	i = x;
	while (++i < video_num_columns) {
		*p = *(p+1);
		p++;
	}
	*p = video_erase_char;
}

/**
 * delete_line - 删除光标所在行
 *
 * 临时把滚动范围设为当前行到屏幕末行，再上滚一行，使下面的内容整体上移，
 * 末行变为空白。
 */
static void delete_line(void)
{
	int oldtop,oldbottom;

	oldtop=top;
	oldbottom=bottom;
	top=y;
	bottom = video_num_lines;
	scrup();
	top=oldtop;
	bottom=oldbottom;
}

/**
 * csi_at - 处理 ESC[@ 插入字符
 * @nr: 要插入的空白字符数
 *
 * 在光标处插入 nr 个空白字符；参数缺省为 1 且不超过列数。
 */
static void csi_at(unsigned int nr)
{
	if (nr > video_num_columns)
		nr = video_num_columns;
	else if (!nr)
		nr = 1;
	while (nr--)
		insert_char();
}

/**
 * csi_L - 处理 ESC[L 插入行
 * @nr: 要插入的行数
 *
 * 在光标所在行插入 nr 行；参数缺省为 1 且不超过屏幕行数。
 */
static void csi_L(unsigned int nr)
{
	if (nr > video_num_lines)
		nr = video_num_lines;
	else if (!nr)
		nr = 1;
	while (nr--)
		insert_line();
}

/**
 * csi_P - 处理 ESC[P 删除字符
 * @nr: 要删除的字符数
 *
 * 删除光标处的 nr 个字符；参数缺省为 1 且不超过列数。
 */
static void csi_P(unsigned int nr)
{
	if (nr > video_num_columns)
		nr = video_num_columns;
	else if (!nr)
		nr = 1;
	while (nr--)
		delete_char();
}

/**
 * csi_M - 处理 ESC[M 删除行
 * @nr: 要删除的行数
 *
 * 删除从光标行开始的 nr 行；参数缺省为 1 且不超过屏幕行数。
 */
static void csi_M(unsigned int nr)
{
	if (nr > video_num_lines)
		nr = video_num_lines;
	else if (!nr)
		nr=1;
	while (nr--)
		delete_line();
}

static int saved_x=0;
static int saved_y=0;

/**
 * save_cur - 保存当前光标位置
 *
 * 把当前光标坐标 x、y 保存到 saved_x、saved_y，供 ESC[s 使用。
 */
static void save_cur(void)
{
	saved_x=x;
	saved_y=y;
}

/**
 * restore_cur - 恢复以前保存的光标位置
 *
 * 用 saved_x、saved_y 调用 gotoxy() 恢复光标，供 ESC[u 使用。
 */
static void restore_cur(void)
{
	gotoxy(saved_x, saved_y);
}

/**
 * con_write - 控制台写函数
 * @tty: 指向目标 tty_struct
 *
 * 从 tty 的写队列 write_q 中逐字符取出数据，用 state 状态机识别普通可打印字符、
 * 单字节控制字符和 ESC[... 转义序列：普通字符直接写入显存，换行/回车/退格/制表/
 * 响铃单独处理，CSI 序列则完成光标定位、清屏、滚动区域设置以及字符和行的插入
 * 删除等 VT102 控制操作。处理完一批字符后再把硬件光标同步到当前显存地址。
 */
void con_write(struct tty_struct * tty)
{
	int nr;
	char c;

	nr = CHARS(tty->write_q);
	while (nr--) {
		GETCH(tty->write_q,c);
		switch(state) {
			/* 中文：状态 0，处理普通字符和单字节控制字符。 */
			case 0:
				/* 中文：可打印字符连同当前属性一起写入光标处的显存单元。 */
				if (c>31 && c<127) {
					if (x>=video_num_columns) {
						x -= video_num_columns;
						pos -= video_size_row;
						lf();
					}
					__asm__("movb _attr,%%ah\n\t"
						"movw %%ax,%1\n\t"
						::"a" (c),"m" (*(short *)pos)
						:"ax");
					pos += 2;
					x++;
				} else if (c==27)
					state=1;
				else if (c==10 || c==11 || c==12)
					lf();
				else if (c==13)
					cr();
				else if (c==ERASE_CHAR(tty))
					del();
				else if (c==8) {
					if (x) {
						x--;
						pos -= 2;
					}
				} else if (c==9) {
					c=8-(x&7);
					x += c;
					pos += c<<1;
					if (x>video_num_columns) {
						x -= video_num_columns;
						pos -= video_size_row;
						lf();
					}
					c=9;
				} else if (c==7)
					sysbeep();
				break;
			/* 中文：状态 1，已收到 ESC，继续识别单字符命令或进入 CSI 状态。 */
			case 1:
				state=0;
				if (c=='[')
					state=2;
				else if (c=='E')
					gotoxy(0,y+1);
				else if (c=='M')
					ri();
				else if (c=='D')
					lf();
				else if (c=='Z')
					respond(tty);
				else if (x=='7')
					save_cur();
				else if (x=='8')
					restore_cur();
				break;
			/* 中文：状态 2，刚收到 ESC[，清零参数并记录是否是 '?' 私有序列。 */
			case 2:
				for(npar=0;npar<NPAR;npar++)
					par[npar]=0;
				npar=0;
				state=3;
				if (ques=(c=='?'))
					break;
			/* 中文：状态 3，收集数字参数：分号分隔参数，数字按十进制累加。 */
			case 3:
				if (c==';' && npar<NPAR-1) {
					npar++;
					break;
				} else if (c>='0' && c<='9') {
					par[npar]=10*par[npar]+c-'0';
					break;
				} else state=4;
			/* 中文：状态 4，按 CSI 末尾命令字符执行相应的终端控制操作。 */
			case 4:
				state=0;
				switch(c) {
					case 'G': case '`':
						if (par[0]) par[0]--;
						gotoxy(par[0],y);
						break;
					case 'A':
						if (!par[0]) par[0]++;
						gotoxy(x,y-par[0]);
						break;
					case 'B': case 'e':
						if (!par[0]) par[0]++;
						gotoxy(x,y+par[0]);
						break;
					case 'C': case 'a':
						if (!par[0]) par[0]++;
						gotoxy(x+par[0],y);
						break;
					case 'D':
						if (!par[0]) par[0]++;
						gotoxy(x-par[0],y);
						break;
					case 'E':
						if (!par[0]) par[0]++;
						gotoxy(0,y+par[0]);
						break;
					case 'F':
						if (!par[0]) par[0]++;
						gotoxy(0,y-par[0]);
						break;
					case 'd':
						if (par[0]) par[0]--;
						gotoxy(x,par[0]);
						break;
					case 'H': case 'f':
						if (par[0]) par[0]--;
						if (par[1]) par[1]--;
						gotoxy(par[1],par[0]);
						break;
					case 'J':
						csi_J(par[0]);
						break;
					case 'K':
						csi_K(par[0]);
						break;
					case 'L':
						csi_L(par[0]);
						break;
					case 'M':
						csi_M(par[0]);
						break;
					case 'P':
						csi_P(par[0]);
						break;
					case '@':
						csi_at(par[0]);
						break;
					case 'm':
						csi_m();
						break;
					case 'r':
						if (par[0]) par[0]--;
						if (!par[1]) par[1] = video_num_lines;
						if (par[0] < par[1] &&
						    par[1] <= video_num_lines) {
							top=par[0];
							bottom=par[1];
						}
						break;
					case 's':
						save_cur();
						break;
					case 'u':
						restore_cur();
						break;
				}
		}
	}
	/* 中文：把硬件光标同步到本次处理后的当前显存地址。 */
	set_cursor();
}

/*
 *  void con_init(void);
 *
 * This routine initalizes console interrupts, and does nothing
 * else. If you want the screen to clear, call tty_write with
 * the appropriate escape-sequece.
 *
 * Reads the information preserved by setup.s to determine the current display
 * type and sets everything accordingly.
 */

/**
 * con_init - 控制台初始化
 *
 * 读取 setup.s 保存的显示信息，设置屏幕列数、行数、显存范围、控制端口和清屏属性；
 * 根据显示模式区分单色/彩色以及 MDA/CGA/EGA/VGA，初始化滚动边界和光标位置，
 * 并安装键盘中断门、打开键盘中断。清屏可用带相应转义序列的 tty_write()。
 */
void con_init(void)
{
	register unsigned char a;
	char *display_desc = "????";
	char *display_ptr;

	video_num_columns = ORIG_VIDEO_COLS;
	video_size_row = video_num_columns * 2;
	video_num_lines = ORIG_VIDEO_LINES;
	video_page = ORIG_VIDEO_PAGE;
	video_erase_char = 0x0720;
	
	if (ORIG_VIDEO_MODE == 7)			/* Is this a monochrome display? */
	{
		video_mem_start = 0xb0000;
		video_port_reg = 0x3b4;
		video_port_val = 0x3b5;
		if ((ORIG_VIDEO_EGA_BX & 0xff) != 0x10)
		{
			video_type = VIDEO_TYPE_EGAM;
			video_mem_end = 0xb8000;
			display_desc = "EGAm";
		}
		else
		{
			video_type = VIDEO_TYPE_MDA;
			video_mem_end	= 0xb2000;
			display_desc = "*MDA";
		}
	}
	else								/* If not, it is color. */
	{
		video_mem_start = 0xb8000;
		video_port_reg	= 0x3d4;
		video_port_val	= 0x3d5;
		if ((ORIG_VIDEO_EGA_BX & 0xff) != 0x10)
		{
			video_type = VIDEO_TYPE_EGAC;
			video_mem_end = 0xbc000;
			display_desc = "EGAc";
		}
		else
		{
			video_type = VIDEO_TYPE_CGA;
			video_mem_end = 0xba000;
			display_desc = "*CGA";
		}
	}

	/* Let the user known what kind of display driver we are using */
	
	/* 中文：在屏幕首行末尾显示当前使用的显示驱动标识。 */
	display_ptr = ((char *)video_mem_start) + video_size_row - 8;
	while (*display_desc)
	{
		*display_ptr++ = *display_desc++;
		display_ptr++;
	}
	
	/* Initialize the variables used for scrolling (mostly EGA/VGA)	*/

	/* 中文：初始化滚屏参数：显示从显存开头开始，结束地址为一屏内容的末尾，
	 * 初始可滚动范围为整个屏幕。 */
	origin	= video_mem_start;
	scr_end	= video_mem_start + video_num_lines * video_size_row;
	top	= 0;
	bottom	= video_num_lines;

	/* 中文：用 setup.s 保存的初始光标位置设置当前光标。 */
	gotoxy(ORIG_X,ORIG_Y);
	/* 中文：键盘中断为 INT 33（IRQ1），用陷阱门安装处理例程。 */
	set_trap_gate(0x21,&keyboard_interrupt);
	/* 中文：清除 8259A 主中断控制器中的 IRQ1 掩码，允许键盘中断。 */
	outb_p(inb_p(0x21)&0xfd,0x21);
	/* 中文：读一下 0x61 端口并复位键盘控制器，清除残留的按键状态。 */
	a=inb_p(0x61);
	outb_p(a|0x80,0x61);
	outb(a,0x61);
}
/* from bsd-net-2: */

/**
 * sysbeepstop - 停止蜂鸣
 *
 * 关闭 8253/8254 计数器 2，PC 扬声器停止发声。
 */
void sysbeepstop(void)
{
	/* disable counter 2 */
	outb(inb_p(0x61)&0xFC, 0x61);
}

int beepcount = 0;

/**
 * sysbeep - 控制系统蜂鸣器发声
 *
 * 使能计数器 2，按 0xB6 设置先写低字节再写高字节的模式，装入计数初值 0x637
 * （约 750Hz），并设定蜂鸣时长为 1/8 秒。
 */
static void sysbeep(void)
{
	/* enable counter 2 */
	outb_p(inb_p(0x61)|3, 0x61);
	/* set command for counter 2, 2 byte write */
	outb_p(0xB6, 0x43);
	/* send 0x637 for 750 HZ */
	outb_p(0x37, 0x42);
	outb(0x06, 0x42);
	/* 1/8 second */
	beepcount = HZ/8;	
}
