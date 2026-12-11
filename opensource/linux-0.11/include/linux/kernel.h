/*
 * 内核头文件：包含一些常用的函数原型、宏定义等。
 */
void verify_area(void * addr,int count); // 校验用户空间 addr 起始的 count 字节区间是否可访问
volatile void panic(const char * str); // 内核严重错误：打印 str 后停机，不再返回
int printf(const char * fmt, ...); // 格式化输出到标准设备
int printk(const char * fmt, ...); // 内核打印函数，格式化输出内核消息
int tty_write(unsigned ch,char * buf,int count); // 向指定 tty 写 count 字节数据
void * malloc(unsigned int size); // 内核内存分配，最大一页（4K）
void free_s(void * obj, int size); // 释放由 malloc 分配的对象

#define free(x) free_s((x), 0) // 简化的释放宏，size 传 0

/*
 * 上面英文注释大意为：suser() 目前定义为宏，但将来可能变成一个真正的子程序，
 * 若返回真则设置一个标志（用于 BSD 风格的记账：如果进程使用了 root 特权就给它打标记）。
 * 这意味着应该先做通常的权限检查，最后才检查 suser()。
 * 判断当前进程的有效用户 id 是否为 0（即是否具有超级用户特权）。
 */
#define suser() (current->euid == 0)

