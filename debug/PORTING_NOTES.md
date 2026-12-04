# Linux 0.11 QEMU 调试副本适配记录

目标副本：`debug/linux-0.11-qemu/`  
只读基线：`archive/linux-0.11/`  
方案文档：`debug/linux-0.11-qemu-modernization-plan.md`

本记录只说明工具链/构建适配，不改变内核算法、数据结构、系统调用号和内存布局。

## 1. 构建系统

- 新增 `config.mk`，集中定义现代工具链：
  - `as --32`、`ld`、`ar`
  - `LDFLAGS = -m elf_i386 -Ttext 0x0 -e startup_32`
  - `CFLAGS = -g -O -m32 -std=gnu89 -fcommon -fno-pie -fno-stack-protector -fno-builtin -fleading-underscore -fno-asynchronous-unwind-tables -fomit-frame-pointer -fstrength-reduce`
- 顶层及各子目录 Makefile 统一 `include config.mk`，移除 `gas/gld/gar` 和 GCC 不支持的旧选项。
- 保留各目录原有的 `-nostdinc -Iinclude` / `-I../include` / `-I../../include`，避免误用宿主头文件。
- 保留 `as86/ld86` 编译 16 位 `bootsect.s` 和 `setup.s`。
- `ROOT_DEV` 改为空值，让 `tools/build.c` 使用默认 `(3, 6)`；避免宿主没有 `/dev/hd6` 时 `stat()` 失败。
- 子目录可重定位链接改为 `ld -m elf_i386 -r`，避免 ELF32 目标链接成 ELF64。
- `tools/build` 使用宿主 `gcc -O2 -Wall` 单独编译，不套用内核 CFLAGS。

## 2. 镜像拼装

- `tools/system` 仍是带符号的 32 位 ELF，供 GDB 使用。
- 新增 `objcopy -O binary -R .note -R .comment -R .eh_frame tools/system tools/kernel`。
- `tools/build.c`：
  - `GCC_HEADER` 从 1024 改为 0，并删除旧的 a.out 头校验；
  - 补充 `MAJOR`/`MINOR` 宏，因现代宿主 `<linux/fs.h>` 已不再提供；
  - 把 `(long *) buf` 改为 `(int *) buf`，避免 64 位宿主 `long` 宽度导致头校验错误。
- `Image` 最终由 `bootsect + setup + tools/kernel` 拼成。

## 3. C/汇编兼容性补丁

### 启动与符号

- `boot/head.s`：
  - `.globl` 增加 `startup_32`；
  - `.align 3` 改为 `.align 8`，满足现代 gas 对 8 字节对齐的要求。
- `init/main.c` + `include/unistd.h`：
  - 增加 `__KERNEL_MAIN__`，在该宏下不声明 `fork`/`pause`/`sync` 的全局函数原型；
  - `fork`/`pause`/`sync` 的内联定义加 `always_inline`，防止优化后生成 `call`，破坏进程 0/1 共栈语义。

### 段描述符与远跳转

- `include/linux/sched.h`：
  - `_set_base`：删除冲突的 `"dx"` clobber，使用临时 `__base`，内存操作数改为 `"=m"`；
  - `_set_limit`：删除冲突的 `"dx"` clobber，使用临时 `__limit`，`%0` 改 `"=m"`，`%1` 改 `"+m"`；
  - `switch_to`：`ljmp %0` 改为 `ljmp *%0`，适配现代 gas 的间接远跳转语法。

### 内联汇编 clobber 与约束

现代 GCC 不允许把同一个寄存器同时作为输入/输出操作数和 clobber。按“保持指令语义不变”的原则移除或调整：

- `include/string.h`：修正 `strlen`、`strchr`、`memchr`、`memcpy`、`memset` 等函数的约束和 clobber。
- `include/asm/memory.h`：`memcpy` 移除与 `"D"/"S"/"c"` 冲突的 clobber。
- `include/asm/segment.h`：`get_fs_byte` 用 `"=q"`，`put_fs_byte` 用 `"q"`，避免 8 位寄存器约束错误。
- `mm/memory.c`：`copy_page`、`get_free_page` 移除冲突 clobber。
- `fs/bitmap.c`、`fs/buffer.c`、`fs/namei.c`：移除冲突 clobber。
- `kernel/chr_drv/console.c`、`kernel/blk_drv/hd.c`、`kernel/blk_drv/floppy.c`、`kernel/printk.c`：移除冲突 clobber 或改用不被破坏的寄存器。
- `kernel/chr_drv/keyboard.S`：`xorl %al,%al` 改为 `xorb %al,%al`；`call key_table(...)` 改为 `call *key_table(...)`。

### 赋值语法

- `fs/exec.c`：把非法的“强制转换后作为左值”的赋值链拆成两步，保持原逻辑。
- `lib/malloc.c`：同样的赋值链拆成两步。

### 符号可见性

- `kernel/chr_drv/console.c`：`attr` 去掉 `static`，使原有 `movb _attr,%%ah` 内联汇编能解析到全局符号。

## 4. QEMU 与根文件系统

- 下载根文件系统镜像 `hdc-0.11.img`（来自 GitHub `wwqdrh/linux-lab` Release）。
- 创建空的第一块 IDE 硬盘 `empty-hda.img`，确保 BIOS 报告第二块硬盘，匹配默认根设备 `(3, 6)`。
- 顶层 Makefile 新增：
  - `make start`：从软盘启动 QEMU；
  - `make debug`：以 `-s -S` 启动 QEMU，等待 GDB 连接。

## 5. 验证结果

### 构建

执行 `make clean && make` 成功，输出：

```text
Root device is (3, 6)
Boot sector 512 bytes.
Setup is 312 bytes.
System is 104993 bytes.
```

产物检查：

- `tools/system`：ELF 32-bit LSB executable, Intel 80386
- `tools/kernel`：raw data
- `Image`：DOS/MBR boot sector
- `readelf -S tools/system` 无 `.eh_frame`
- `nm tools/system` 包含 `_main`、`startup_32`、`_current`、`_attr`
- `objdump -d tools/system` 中 `main` 附近无 `call fork` / `call pause`

### 运行与调试

- 无终端环境下 `make start` 的 `-display curses` 会提示 `We need a terminal output`；需要在真实终端或图形终端中运行。
- 使用无界面 QEMU + monitor 截图时能看到 SeaBIOS 与 `Loading system ...`，但未在无终端环境中确认到 shell 提示符。
- GDB 检查确认：
  - 断点 `0x7c00` 命中，bootsect 正常执行；
  - 断点 `_main` 命中，内核能执行到 `init/main.c:main()`；
  - 继续运行后 EIP 位于 `_schedule`（`0x6af2` 范围内），符合 task0 空闲循环行为。

## 6. 未做事项

- 未在带图形/终端的交互环境中最终确认 `/bin/sh` 提示符。
- 未对第三方镜像内容进行任何修改。
- 未修改只读基线 `archive/linux-0.11/`。
