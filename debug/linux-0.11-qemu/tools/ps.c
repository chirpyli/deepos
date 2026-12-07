/*
 * ps：通过新增的系统调用 72 让内核打印任务表。
 * 0.11 没有 /proc，也没有 getdents 之类的接口可用。
 */
static int sys3(int nr,int a,int b,int c)
{
	int r;
	__asm__ volatile ("int $0x80"
		: "=a" (r)
		: "0" (nr), "b" (a), "c" (b), "d" (c)
		: "memory");
	return r;
}

void _start(void)
{
	sys3(72,0,0,0);		/* sys_ps */
	sys3(1,0,0,0);		/* exit */
	for (;;)
		;
}
