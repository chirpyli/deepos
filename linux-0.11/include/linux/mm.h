#ifndef _MM_H
#define _MM_H

#define PAGE_SIZE 4096 // 内存页面大小 4K

extern unsigned long get_free_page(void); // 申请一页空闲内存，返回其物理地址
extern unsigned long put_page(unsigned long page,unsigned long address); // 把物理页 page 映射到线性地址 address
extern void free_page(unsigned long addr); // 释放地址 addr 处的物理页

#endif
