---
title: "Linux 启动过程中的启动扇区（bootsect）"
slug: linux-0-11-boot-sector
description: "从 BIOS 到 setup，讲清楚 bootsect 为什么存在、需要完成哪些工作，以及它如何用实模式 BIOS 中断把 setup 和 system 载入内存。"
category: linux0.11
order: 10
tags: [linux-0.11, boot, bootsect, bios, real-mode]
draft: false
---

# Linux 启动过程中的启动扇区（bootsect）

Linux 0.11 的启动过程可以拆成一条清晰的链路：

```text
BIOS → bootsect.s → setup.s → head.s → main()
```

其中 `bootsect.s` 是这条链路的第一段内核代码。它运行在 **x86 实模式**下，位于启动设备的第一个 512 字节扇区中。它的任务不是初始化整个内核，而是完成一件非常关键的事：**把后续启动阶段需要的 setup 和 system 读进内存，并把控制权交给 setup**。

理解bootsect，关键是理解早期PC启动机制中的一个根本限制：BIOS只负责把启动扇区读入内存，并不知道如何加载一个完整的Linux内核，因此必须先有一段小程序把内核加载起来。

## 1. 启动扇区

**启动扇区（boot sector）** 是启动设备上被 BIOS 首先读取并执行的 **512 字节扇区**。它不是普通文件，也不是由文件系统管理的一段数据，而是按照物理位置存放在启动设备最前面的裸二进制内容。

在传统 BIOS 启动流程中，BIOS 并不认识 Linux 内核，也不认识 ext、MINIX 或其他文件系统。它只做一件非常机械的事情：从启动设备读取第一个扇区，把它放到物理地址 `0x7C00`，然后跳转到那里执行。

```mermaid
flowchart LR
    A["启动设备<br/>软盘或硬盘"] --> B["读取第一个扇区<br/>512 字节"]
    B --> C["装载到内存<br/>0x0000:0x7C00"]
    C --> D["检查最后两个字节<br/>是否为 0xAA55"]
    D --> E["跳转执行<br/>启动扇区中的代码"]
```

**为什么是 512 字节？**

早期磁盘以扇区为基本读写单位，传统 BIOS 磁盘服务的默认扇区大小是：

```text
512 字节
```

BIOS 不会因为这是一个操作系统内核就多读一些内容。它只知道“读取一个扇区”，于是启动阶段的第一步就被限制在 512 字节以内。

这带来一个重要矛盾：

```text
一个扇区只有 512 字节；
Linux 0.11 内核远大于 512 字节。
```

因此，启动扇区里的程序必须足够小，并且它唯一的重要任务就是：**把更大的 setup 和 system 从磁盘读入内存**。


## 2. bootsect 在整体启动链路中的位置

```mermaid
flowchart LR
    A["CPU 复位<br/>执行 BIOS"] --> B["BIOS 按启动顺序<br/>读取第一个扇区"]
    B --> C["扇区末尾检查<br/>0xAA55"]
    C --> D["装载 bootsect<br/>到 0x7C00"]
    D --> E["bootsect<br/>加载 setup 和 system"]
    E --> F["setup.s<br/>探测硬件并进入保护模式"]
    F --> G["head.s<br/>建立 GDT/IDT/页表"]
    G --> H["main()<br/>正式内核初始化"]
```

从图上看，`bootsect` 处在 **BIOS 与 setup 之间**。它是 BIOS 交给内核控制权后的第一段代码。

它的边界也很重要：

- bootsect 不负责进入保护模式；
- 不负责建立页表；
- 不负责挂载根文件系统；
- 不负责进程调度；
- ==只负责把后续代码装进内存，然后跳转到 `setup.s`==。


## 3. 为什么需要 bootsect

CPU刚上电时几乎什么软件环境都没有；操作系统还在磁盘上，CPU自己不知道如何读磁盘、初始化内存和显示设备。BIOS提供了一段上电即可运行的固件，作为“硬件 → 启动程序 → 操作系统”之间的桥梁。

### 3.1 BIOS 一次只能读入一个很小的扇区

传统 BIOS 启动流程中，BIOS 会从启动设备读取第一个扇区，并把它放到物理地址 `0x7C00`，然后跳转到那里执行。

一个标准扇区只有：

```text
512 字节
```

而 Linux 0.11 的内核远远大于 512 字节。因此必须有一个很小的程序先把剩下的内容读进来。这就是 bootsect 存在的根本原因。

### 3.2 BIOS 不懂 Linux 内核格式

BIOS 只知道如何读取磁盘扇区，不知道：

- 哪里是 `setup.s`；
- 哪里是 `system`；
- 哪些扇区属于内核；
- 内核镜像如何布局；
- 根文件系统在哪里。

bootsect必须充当一层“最小加载器”：把后续启动阶段需要的 setup 和 system 读进内存，并把控制权交给 setup。


### 3.3 内核自己还不能运行

在 bootsect 执行时，环境还非常原始：

- CPU 处于 16 位实模式；
- 没有虚拟内存；
- 没有页表；
- 没有 C 运行时；
- 没有文件系统驱动；
- 没有中断描述符表；
- 没有内核堆和栈环境。

所以此时不能依赖普通的C代码或现代库函数，只能使用BIOS中断和少量汇编代码。BIOS在CPU上电后、操作系统接管前，完成硬件初始化，并把启动设备的第一个扇区加载到内存中执行，同时为早期启动代码提供一组实模式基础服务。


## 4. bootsect 的核心功能

`bootsect.s` 需要完成的工作可以概括为八件事：

```mermaid
flowchart TD
    A["bootsect 开始<br/>0x0000:0x7C00"] --> B["把自己搬到<br/>0x90000"]
    B --> C["用 int 0x13<br/>加载 setup 到 0x90200"]
    C --> D["用 int 0x13<br/>获取磁盘参数"]
    D --> E["用 int 0x10<br/>打印 Loading system"]
    E --> F["调用 read_it<br/>加载 system 到 0x10000"]
    F --> G["确定 ROOT_DEV<br/>关闭软驱马达"]
    G --> H["跳转 setup<br/>0x9020:0000"]
```

具体来说：

1. **自我搬移**  
   从 `0x7C00` 搬到 `0x90000`，让出初始加载位置。

2. **加载 setup**  
   从启动盘第 2 扇区开始读取 4 个扇区，放到 `0x90200`。

3. **获取磁盘参数**  
   调用 BIOS `int 0x13` 的 `AH=0x08` 功能，获取每磁道扇区数。

4. **打印启动提示**  
   调用 BIOS `int 0x10` 显示：

   ```text
   Loading system ...
   ```

5. **加载 system**  
   把 Linux 内核主体加载到 `0x10000`。

6. **避免跨 64KB 边界**  
   实模式下段内偏移只有 16 位，加载代码必须小心处理段边界。

7. **确定根设备**  
   使用源码中的 `ROOT_DEV`，或者在必要时根据软盘类型推断。

8. **跳转到 setup**  
   执行：

   ```asm
   jmpi 0,SETUPSEG
   ```

   把控制权交给 `setup.s`。



## 5. 一次完整启动的时序图

```mermaid
sequenceDiagram
    participant BIOS
    participant Boot as bootsect
    participant Disk as 启动设备
    participant Setup as setup.s

    BIOS->>Boot: 读取第 1 扇区到 0x7C00
    Boot->>Boot: 检查 0xAA55 后跳转执行
    Boot->>Boot: 自我搬移到 0x90000
    Boot->>Disk: int 0x13 读取 setup 4 个扇区
    Disk-->>Boot: setup → 0x90200
    Boot->>Disk: int 0x13 获取磁盘参数
    Boot->>Boot: 保存 sectors
    Boot->>BIOS: int 0x10 打印 Loading system
    Boot->>Disk: read_it 读取 system
    Disk-->>Boot: system → 0x10000
    Boot->>Boot: 确定 ROOT_DEV，关闭软驱马达
    Boot->>Setup: jmpi 0,SETUPSEG
```



