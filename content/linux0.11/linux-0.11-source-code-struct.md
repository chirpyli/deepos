---
title: Linux 0.11版本源码目录结构
slug: linux-0-11-source-code-struct
description: linux-0.11 共 约1.3万行代码，是早期Linux典型的单内核结构：引导代码、内核核心、内存管理、文件系统、设备驱动和少量用户态库按功能直接分目录，没有后来版本的 arch/、drivers/ 等分层。
category: linux0.11
order: 100
tags: [linux-0.11, kernel, source-code]
draft: false
---

# Linux 0.11版本源码目录结构

`linux-0.11` 共 **约1.3万行代码**，是早期Linux典型的单内核结构：引导代码、内核核心、内存管理、文件系统、设备驱动和少量用户态库按功能直接分目录，没有后来版本的 `arch/`、`drivers/` 等分层。

## 目录结构与职责

| 目录                | 文件数 | 主要内容与职责                                                                                                                                                                                                                                                                                                |
| ------------------- | -----: | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `boot/`           |      3 | `bootsect.s`（BIOS 引导扇区）、`setup.s`（探测硬件、进入保护模式）、`head.s`（保护模式入口，建立 GDT/IDT/页表后跳到 `main`）                                                                                                                                                                          |
| `init/`           |      1 | 仅 `main.c`：内核初始化总入口，依次初始化内存、陷阱、块/字符设备、终端、时间、调度、缓冲区、硬盘和软盘，最后 `fork` 出 `init()` 执行 `/etc/rc` 并启动 shell                                                                                                                                           |
| `kernel/`         |     28 | 内核核心：`sched.c` 调度、`fork.c`/`exit.c` 进程生命周期、`signal.c` 信号、`sys.c` 系统调用、`traps.c` 中断/异常、`panic.c`、`printk.c`/`vsprintf.c` 日志输出、`system_call.s` (`int 0x80`)、`asm.s` 底层汇编；子目录存放驱动和数学仿真                                               |
| `kernel/blk_drv/` |     — | 块设备层：`ll_rw_blk.c` 通用块设备请求队列，`hd.c` 硬盘，`floppy.c` 软盘，`ramdisk.c` 内存盘，`blk.h` 公共定义                                                                                                                                                                                      |
| `kernel/chr_drv/` |     — | 字符设备：`tty_io.c`/`tty_ioctl.c` TTY 核心，`console.c` 控制台，`keyboard.S` 键盘，`serial.c`/`rs_io.s` 串口                                                                                                                                                                                     |
| `kernel/math/`    |     — | `math_emulate.c`：在没有数学协处理器时通过 `int 7` 软件仿真浮点指令                                                                                                                                                                                                                                       |
| `mm/`             |      3 | `memory.c` 物理内存管理、缺页异常处理和按需分页，`page.s` 页异常入口汇编                                                                                                                                                                                                                                  |
| `fs/`             |     18 | 文件系统：`buffer.c` 缓冲区缓存，`inode.c`/`super.c`/`bitmap.c` 索引节点、超级块和位图，`namei.c` 路径解析，`open.c`/`read_write.c`/`exec.c` 等文件操作，`pipe.c` 管道，`block_dev.c`/`char_dev.c`/`file_dev.c` 设备文件访问                                                          |
| `include/`        |     32 | 公共头文件；`include/asm/` 是 x86 底层接口（`io.h`、`system.h`、`segment.h`、`memory.h`），`include/linux/` 是内核内部数据结构（`sched.h`、`fs.h`、`mm.h`、`tty.h`、`sys.h` 等），`include/sys/` 和根级头文件提供用户态接口（`unistd.h`、`signal.h`、`fcntl.h`、`time.h` 等） |
| `lib/`            |     13 | C 库子集：`malloc.c`、`string.c`、`open.c`、`write.c`、`wait.c` 等系统调用封装；构建时 `lib.a` 也被链入内核，供内核 `init()` 使用                                                                                                                                                               |
| `tools/`          |      1 | `build.c`：把引导扇区、setup 和内核 ELF 目标文件拼成可启动的 `Image` 镜像，并写入根设备号                                                                                                                                                                                                                 |

## 构建链路

顶层 `Makefile` 展示了清晰的产物关系：

1. `as86`/`ld86` 汇编 16 位 `boot/bootsect.s`、`boot/setup.s`；
2. `gcc`/`gas`/`gld` 编译各子目录，分别产出 `kernel/kernel.o`、`mm/mm.o`、`fs/fs.o`、驱动库、`math.a`、`lib.a`；
3. 链接 `boot/head.o + init/main.o + 上述归档` 得到 `tools/system`；
4. `tools/build` 将 bootsect、setup、system 合并为根目录的 `Image`；默认 `ROOT_DEV=/dev/hd6`，`make disk` 可写入软盘设备。

## 启动链路

`BIOS → bootsect.s → setup.s → head.s → init/main.c:main()`，随后在 `main()` 中完成 `mem_init → trap_init → 设备/TTY/时间/调度/缓冲初始化 → sti → move_to_user_mode()`，再 `fork()` 进入 `init()` 挂载根文件系统并执行 `/etc/rc` 与 `/bin/sh`。这条主线正好把上述目录串起来：boot 负责进入内核态，mm/kernel/fs/驱动完成内核初始化，lib 和 tools 分别支撑初始化代码与镜像生成。

值得注意的特点是：**架构强绑定 x86 实模式到保护模式**（16 位和 32 位使用两套汇编工具链）、**头文件同时服务内核与用户接口**、**驱动直接挂在 `kernel/` 下**，整体体现了 0.11 版本紧凑、扁平、无抽象层的早期设计。
