/*
 *  NOTE!!! memcpy(dest,src,n) assumes ds=es=normal data segment. This
 *  goes for all kernel functions (ds=es=kernel space, fs=local data,
 *  gs=null), as well as for all well-behaving user programs (ds=es=
 *  user data space). This is NOT a bug, as any user program that changes
 *  es deserves to die if it isn't careful.
 */
/*
 * 注意：memcpy(dest,src,n) 假定 DS 和 ES 都指向普通数据段。所有内核函数都遵循这一点
 * （DS=ES=内核空间，FS=局部数据，GS=NULL），行为良好的用户程序也一样（DS=ES=用户数据空间）。
 * 这不是 bug；任何随意修改 ES 的用户程序如果不小心，后果自负。
 */

/*
 * 内存块复制：从源地址 src 处复制 n 个字节到目的地址 dest 处。
 * 参数：dest - 目的地址；src - 源地址；n - 复制字节数。
 * %0 - EDI 目的地址 dest；%1 - ESI 源地址 src；%2 - ECX 字节数 n。
 */
#define memcpy(dest,src,n) ({ \
void * _res = dest; /* 保存目的地址作为返回值。 */\
__asm__ ("cld;rep;movsb" /* 从 DS:ESI 复制到 ES:EDI，并递增 ESI/EDI；复制 ECX 个字节。 */\
	::"D" ((long)(_res)),"S" ((long)(src)),"c" ((long) (n)) /* 输入：目的、源和字节数。 */\
	:"di","si","cx"); /* 通知编译器这些寄存器被修改。 */\
_res; \
})
