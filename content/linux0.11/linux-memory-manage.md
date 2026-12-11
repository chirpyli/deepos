---
title: "Linux 0.11 内存管理机制"
slug: linux-memory-manage
description: "从操作系统为什么需要内存管理出发，讲清楚地址空间抽象、分段与分页、物理页管理、写时复制、按需加载和页面回收。"
category: linux0.11
order: 5
tags: [linux-0.11, memory-management, paging]
draft: false
---

# Linux 0.11 内存管理机制
我们需要对内存资源进行管理，必须建立一个内存管理机制，能够解决如下问题：

| 问题 | 如果不管会怎样 | 操作系统解决方案 | Linux 0.11 中的实现 |
|---|---|---|---|
| 地址冲突 | 程序 A 可能覆盖程序 B | 地址空间抽象 | 分段 + 分页 |
| 内存有限 | 程序无法全部装入 | 虚拟内存 | 线性地址空间 + 物理页映射 |
| 权限混乱 | 用户程序可改内核 | 特权级 + 页保护 | Ring 0/3、页表 R/W、U/S 位 |
| 物理页分配 | 内存碎片、重复占用 | 按固定页管理 | 4KB 页 + `mem_map[]` |
| `fork` 太慢 | 创建进程要复制全部内存 | 写时复制 | `copy_page_tables()` + COW 缺页 |
| 程序启动太慢 | 必须一次性读入全部程序 | 按需加载 | `do_no_page()` + 缺页异常 |


## 操作系统管理内存资源
操作系统管理内存，本质上是在维护三种关系：  
```mermaid
flowchart TB
    subgraph P["进程视角"]
        A1["进程 0<br/>自己的地址空间"]
        A2["进程 1<br/>自己的地址空间"]
        A3["进程 2<br/>自己的地址空间"]
    end

    subgraph M["内核维护的映射"]
        B1["段表 / LDT"]
        B2["页目录 / 页表"]
        B3["mem_map[]<br/>物理页账本"]
    end

    subgraph H["硬件视角"]
        C1["物理页框 0"]
        C2["物理页框 1"]
        C3["物理页框 2"]
        C4["物理页框 ..."]
    end

    A1 --> B1
    A2 --> B1
    A3 --> B1
    B1 --> B2
    B2 --> C1
    B2 --> C2
    B2 --> C3
    B2 --> C4
    B3 -.记录占用/共享.-> C1
    B3 -.记录占用/共享.-> C2
    B3 -.记录占用/共享.-> C3
```
这三个层次分别解决不同问题：  
| 层次 | 解决问题 | 核心思想 |
|---|---|---|
| 分段 | 给进程独立的地址空间 | 每个进程有自己的段基址和段限长 |
| 分页 | 把虚拟地址落到物理页 | 线性地址按页映射到物理页框 |
| 物理页账本 | 管理真实内存 | 每页一个引用计数，记录谁在用 |

## 需要解决多个程序地址冲突的问题

如果所有程序都直接使用物理地址，那么编译时必须知道：  
```text
程序 A 放哪里？
程序 B 放哪里？
程序 C 放哪里？
```
这几乎不可维护。程序也不知道自己运行时内存中还有谁。  
操作系统必须让程序看到“自己的地址”，而不是真实物理地址。  
于是出现了三类地址：  
```text
逻辑地址：程序看到的地址，例如 ds:offset
线性地址：段机制转换后的地址
物理地址：最终送到内存芯片上的地址
```
转换过程：  
```mermaid
flowchart LR
    A["逻辑地址<br/>段选择子:段内偏移"] --> B["分段机制<br/>段基址 + 段内偏移"]
    B --> C["线性地址"]
    C --> D["分页机制<br/>页目录 + 页表"]
    D --> E["物理地址"]
```

### 分段机制
Linux 0.11 给每个任务一个 LDT。新进程创建时：  
```c
new_data_base = new_code_base = nr * 0x4000000;
p->start_code = new_code_base;
set_base(p->ldt[1],new_code_base);
set_base(p->ldt[2],new_data_base);
```
`0x4000000` 是 64MB，所以每个任务的线性空间从 `nr * 64MB` 开始：  
```text
task 0 → 0x00000000
task 1 → 0x04000000
task 2 → 0x08000000
task n → n * 64MB
```
程序自己仍然可以从地址 0 附近开始写，因为“段基址”把它搬到了自己的线性空间。  
```mermaid
flowchart TD
    A["程序中的 offset = 0"] --> B["当前进程 LDT"]
    B --> C{"task 1?"}
    C -->|是| D["段基址 = 64MB"]
    D --> E["线性地址 = 64MB + 0"]
    C -->|否，task 2| F["段基址 = 128MB"]
    F --> G["线性地址 = 128MB + 0"]
```
**核心思想：**  
> 分段让不同进程即便使用相同的逻辑地址，也会被转换到不同线性地址区间。

## 分页机制
### 为什么还要分页？
采用分段机制管理内存存在一些缺点，而分页机制能够解决：
- 分段机制，段必须物理连续，而分页不存在此问题，任何空闲页都能被使用。
- 分段机制无法实现写时复制COW，而分页只需要复制页表即可。
- 分段无法实现按需加载，需要一次性读入全部程序，而分页机制则可以按需加载，如内存不存在，则产生缺页异常，从磁盘读入对应页到内存即可。

所以 Linux 0.11 在分段之后又开启分页。80386 的 32 位线性地址被拆成三段：  
```text
┌────────────┬────────────┬──────────────┐
│ 页目录索引 10 │ 页表索引 10  │ 页内偏移 12 位 │
└────────────┴────────────┴──────────────┘
```
转换过程：  

![image](../assets/linux0.11/Linux-0.11-页目录项-页表图.png)


页目录项指向页表，页表项指向最终的 4KB 物理页。  

![image](../assets/linux0.11/Linux-0.11-线性地址-物理地址.png)


现代Linux已全面采用分页机制，不再使用分段机制。

```mermaid
flowchart TD
    A["进程地址空间需求"] --> B["段机制 / LDT<br/>确定线性地址范围"]
    B --> C["页表<br/>完成线性地址到物理页映射"]
    C --> D["物理内存"]

    E["mem_map[]<br/>记录物理页占用/共享"] --> C
    F["get_free_page()<br/>分配物理页"] --> E
    G["put_page()<br/>建立页表映射"] --> C

    H["page.s 缺页异常"] --> I["do_no_page()<br/>按需加载"]
    I --> C

    H --> J["do_wp_page()<br/>写时复制"]
    J --> C

    K["free_page_tables()<br/>释放地址空间"] --> C

```

### 页管理
Linux 0.11中`mem_map`是物理页引用计数数组，记录物理页的占用情况。当进程需要内存（内存页）时，由操作系统内核决定并分配物理内存页给用户进程，因此需要操作系统来管理物理内存页，并且需要知道哪些物理页被占用，哪些物理页是空闲的。
```c++
/*
 * mem_map[] 是物理页的引用计数/占用表：
 * 0 表示空闲，非 0 表示已占用；值大于 1 通常表示多个进程共享该页。
 */
static unsigned char mem_map [ PAGING_PAGES ] = {0,};
```
每个物理页对应 `mem_map[]` 一个字节：  
| 值 | 含义 |
|---|---|
| 0 | 空闲 |
| 1 | 被一个页表项引用 |
| 2 | 被两个页表项引用，通常是共享页 |
| 100 | 保留或永久占用 |



### 申请页、映射页、释放页
管理物理内存需要三个基本动作：  
```mermaid
flowchart TD
    A["get_free_page()"] --> A1["找 mem_map[] 中值为 0 的页"]
    A1 --> A2["标记为已占用"]
    A2 --> A3["清零 4KB 页"]
    A3 --> A4["返回物理地址"]

    B["put_page(page, address)"] --> B1["必要时分配页表"]
    B1 --> B2["写入页表项<br/>page | 7"]

    C["free_page(addr)"] --> C1["减少 mem_map[] 引用计数"]
    C1 --> C2["引用为 0 时释放"]
```

当进程申请内存页资源时，需要先`get_free_page()`获取一个空闲的物理页，然后通过`put_page()`建立线性地址到物理页的映射，即页表项，即进程虚拟地址使用的具体是哪个物理页。

```c++
/*
 * 把物理页 page 映射到指定的线性地址 address：
 * page: 已经分配好的物理页起始地址
 * address: 需要映射的线性地址
 * 例如：
 *      page     = 0x00123000
 *      address  = 0x04000000
 * 含义： 把物理页 0x00123000 映射到线性地址 0x04000000
 * 映射完成后，CPU 访问 0x04000000 时，就会通过页表找到物理页 0x00123000。
 * 必要时为该地址分配页表，然后写入页表项（P/RW/US=7）。
 */
unsigned long put_page(unsigned long page,unsigned long address)
{
	unsigned long tmp, *page_table;
    // 获取线性地址最高10位，即页目录项，查一级页表
    // 页目录表物理内存起始地址为0
	page_table = (unsigned long *) ((address>>20) & 0xffc);
	if ((*page_table)&1) // 测试页目录项的 P 位，为 1 表示该线性地址区间对应的页表已经存在
        // 如果页表存在，低12位置零，获取页表的物理基地址 
		page_table = (unsigned long *) (0xfffff000 & *page_table);
	else {
        // 如果页目录项不存在，就分配一页物理内存作为页表
		if (!(tmp=get_free_page()))
			return 0;
		*page_table = tmp|7;
		page_table = (unsigned long *) tmp;
	}
    // 将物理页的起始地址写入页表项，同时设置标志位，0000 0111
    // P： 1 表示存在，0 表示不存在
    // R/W: 1 表示可写，0 表示只读
    // U/S： 用户态是否可访问 1表示用户态可访问
    // page是物理页基地址，其低12为为0，可以通过 | 设置标识位
	page_table[(address>>12) & 0x3ff] = page | 7;	/* P=1,R/W=1,U/S=1 */
/* no need for invalidate */
	return page;
}
```

设置了页权限保护，当权限不满足时，CPU 产生页异常：
- 写只读页 → 写保护异常
- 访问不存在页 → 缺页异常
- 用户访问内核页 → 保护异常
因此，页表不仅是地址映射表，也是内存保护表。
```c++
    // 将物理页的起始地址写入页表项，同时设置标志位，0000 0111
    // P： 1 表示存在，0 表示不存在
    // R/W: 1 表示可写，0 表示只读
    // U/S： 用户态是否可访问 1表示用户态可访问
    // page是物理页基地址，其低12为为0，可以通过 | 设置标识位
page_table[(address>>12) & 0x3ff] = page | 7;	/* P=1,R/W=1,U/S=1 */
```
  
## 写时复制

写时复制的思想是：  
> **先共享，真正要写时再复制。**

`fork` 时：  
```text
父进程页表 ─┐
            ├── 同一个物理页
子进程页表 ─┘
```
然后内核把这批页设为只读。  
当某一方写入时：  
```text
写只读页
    ↓
页异常
    ↓
内核复制物理页
    ↓
写入方页表指向新页
    ↓
新页设为可写
    ↓
重新执行写指令
```
这样做的好处：
- 节约内存
- 加快进程创建速度（仅复制页表即可，无需复制全部内存页，对于现代应用程序当进程占用内存很大的时候，其实页表也不小，现代Linux可以使用大页机制减小这个页表的大小）


```mermaid
flowchart TD
    A["fork"] --> B["复制页表，不复制物理页"]
    B --> C["父子页表指向同一物理页"]
    C --> D["共享页设为只读"]

    D --> E{"有人写入?"}
    E -->|否| F["继续共享"]
    E -->|是| G["写保护页异常"]

    G --> H["do_wp_page()"]
    H --> I["un_wp_page()"]
    I --> J{"引用计数为 1?"}
    J -->|是| K["直接恢复可写"]
    J -->|否| L["分配新页并复制内容，旧页引用计数减1"]
    L --> M["当前进程映射新页"]
    M --> N["重新执行写指令"]
    K --> N
```

源码：
```c++
// fork核心处理函数
copy_process()
--> copy_mem(nr,p)
    --> copy_page_tables(old_data_base,new_data_base,data_limit) // 复制页表
```
复制页表核心函数`copy_page_tables`：
1. 为子进程分配新的页表页
2. 复制父进程页表项
3. 让父子页表项指向同一物理页
4. 清除`R/W`位，设置为只读 （原父进程可写，从此刻开始，父子进程皆不可写）
5. 增加 mem_map[] 引用计数
```c++
/**
 * copy_page_tables - 复制页目录/页表以支持 fork 时共享物理页面
 * @from: 源线性地址，必须按 4MB 对齐
 * @to: 目标线性地址，必须按 4MB 对齐
 * @size: 复制范围长度，按 4MB 向上取整
 *
 * 复制页表项并把可写页改为只读，后续写访问由 do_wp_page() 触发写时复制（COW）。
 * from==0 表示第一次 fork 复制内核空间，只复制前 160 页（640KB）；低 1MB 页面
 * 不参与写时复制，直接与内核共享。
 *
 * Return: 成功返回 0；分配页表失败时返回 -1。
 */
int copy_page_tables(unsigned long from,unsigned long to,long size)
{
	unsigned long * from_page_table;
	unsigned long * to_page_table;
	unsigned long this_page;
	unsigned long * from_dir, * to_dir;
	unsigned long nr;

	if ((from&0x3fffff) || (to&0x3fffff))
		panic("copy_page_tables called with wrong alignment");
	from_dir = (unsigned long *) ((from>>20) & 0xffc); /* _pg_dir = 0 */
	to_dir = (unsigned long *) ((to>>20) & 0xffc);
	size = ((unsigned) (size+0x3fffff)) >> 22;
	for( ; size-->0 ; from_dir++,to_dir++) {
		if (1 & *to_dir)
			panic("copy_page_tables: already exist");
		if (!(1 & *from_dir))
			continue;
		from_page_table = (unsigned long *) (0xfffff000 & *from_dir);
		if (!(to_page_table = (unsigned long *) get_free_page()))
			return -1;	/* Out of memory, see freeing */
		*to_dir = ((unsigned long) to_page_table) | 7;
		nr = (from==0)?0xA0:1024;	/* 内核空间首次 fork 只复制 160 页=640KB */
		for ( ; nr-- > 0 ; from_page_table++,to_page_table++) {
			this_page = *from_page_table;
			if (!(1 & this_page))
				continue;
			this_page &= ~2;	/* 清 R/W 位，为写时复制做准备 */
			*to_page_table = this_page;
			if (this_page > LOW_MEM) {
				*from_page_table = this_page;
				this_page -= LOW_MEM;
				this_page >>= 12;
				mem_map[this_page]++;
			}
		}
	}
	invalidate();
	return 0;
}
```

当父子进程任何一方对共享物理页执行写操作时，会产生页面出错异常中断，此时CPU会执行系统提供的异常处理函数`do_wp_page`来处理，`do_wp_page`会对这块导致写入异常中断的物理页面进行`un_wp_page`取消共享操作。`un_wp_page`会判断当时是否还处在共享的状态，如果已经不再共享了，则直接恢复可写，如果还在共享状态，则会重新分配一个物理页面，并将原页面的内容复制到新页面，然后将当前进程的页表指向新页面，并将新页面的权限设置为可写，然后重新执行写操作，另外需要将旧页面的引用计数减一。

```c++
/**
 * un_wp_page - 解除页表项的写保护并完成写时复制
 * @table_entry: 指向目标页表项的指针
 *
 * 若物理页只被当前进程引用，直接恢复可写并刷新 TLB；
 * 否则分配新页、复制旧页内容、更新页表并减少旧页引用计数。
 */
void un_wp_page(unsigned long * table_entry)
{
	unsigned long old_page,new_page;

	old_page = 0xfffff000 & *table_entry;
	if (old_page >= LOW_MEM && mem_map[MAP_NR(old_page)]==1) {	/* 未被共享 */
		*table_entry |= 2;
		invalidate();
		return;
	}
	if (!(new_page=get_free_page()))
		oom();
	if (old_page >= LOW_MEM)
		mem_map[MAP_NR(old_page)]--;
	*table_entry = new_page | 7;
	invalidate();
	copy_page(old_page,new_page);	/* 复制旧页内容到新页 */
}	
```

## 需求加载机制
Load on demand需求加载机制，应用程序执行文件中运行所需的代码及数据页并不是一次性全部读入内存，而是按需加载，当程序运行过程中，当执行所需的页面在内存中不存在时会删除一个缺页异常，此时内核的缺页异常处理程序会根据缺页异常的具体线性地址把执行文件中相关的代码页从文件系统中加载到物理内存页面中。这样，在调用execve()后，系统能够让执行程序立即开始执行，无需等待多次的块设备I/O操作把整个执行文件映像加载到内存中才开始运行。

按需加载流程
```mermaid
flowchart TD
    A["访问线性地址"] --> B{"页表项 P=1?"}
    B -->|是| C["正常访问"]
    B -->|否| D["缺页异常 int 14"]

    D --> E["CR2 保存出错地址"]
    E --> F["do_no_page(address)"]

    F --> G{"地址在可执行文件范围内?"}
    G -->|否| H["分配全零匿名页<br/>BSS / 栈"]
    G -->|是| I["能否共享已加载页面?"]

    I -->|能| J["共享只读页面"]
    I -->|不能| K["分配物理页"]

    K --> L["从可执行文件读取对应块"]
    L --> M["put_page() 建立映射"]

    H --> N["重新执行原指令"]
    J --> N
    M --> N
```
`do_no_page()` 的关键逻辑是：  
```c
if (!current->executable || tmp >= current->end_data)
    get_empty_page(address);   // 匿名零页
else {
    share_page(tmp);           // 尝试共享
    // 否则从可执行文件读取页面
}
```

```c++
/**
 * do_no_page - 处理缺页异常并按需建立页面
 * @error_code: 页面异常错误码
 * @address: 引发缺页的线性地址
 *
 * 若地址超出可执行文件数据范围或进程没有可执行文件，分配匿名零页；
 * 否则尝试与共享同一 executable 的任务共享页面，或分配物理页并从文件读入
 * 4 个 1KB 块、清零页尾，最后建立映射。映射失败时释放页面并触发 OOM。
 */
void do_no_page(unsigned long error_code,unsigned long address)
{
	int nr[4];
	unsigned long tmp;
	unsigned long page;
	int block,i;

	address &= 0xfffff000;
	tmp = address - current->start_code;	/* 页在进程地址空间中的偏移 */
	if (!current->executable || tmp >= current->end_data) {	/* 超出文件数据区：匿名页 */
		get_empty_page(address);
		return;
	}
	if (share_page(tmp))
		return;
	if (!(page = get_free_page()))
		oom();
/* remember that 1 block is used for header */
	block = 1 + tmp/BLOCK_SIZE;	/* 可执行文件第0块是文件头，数据从第1块开始 */
	for (i=0 ; i<4 ; block++,i++)	/* 一页4KB = 4个1KB块 */
		nr[i] = bmap(current->executable,block);
	bread_page(page,current->executable->i_dev,nr);
	i = tmp + 4096 - current->end_data;	/* 页尾超出 end_data 的部分需要清零 */
	tmp = page + 4096;
	while (i-- > 0) {
		tmp--;
		*(char *)tmp = 0;
	}
	if (put_page(page,address))
		return;
	free_page(page);
	oom();
}
```