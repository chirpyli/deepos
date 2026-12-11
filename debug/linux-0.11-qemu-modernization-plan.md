# Linux 0.11 QEMU 调试副本现代化适配方案

日期：2026-12-04
目标目录：`debug/linux-0.11-qemu/`
目标：在不改变原版语义的前提下，使该副本能用现代工具链编译、用 QEMU 启动、用 GDB 进行源码级调试。

## 1. 现状与目标边界

### 1.1 现状检查

- `debug/linux-0.11-qemu/` 与只读基线 `archive/linux-0.11/` 目前完全一致，是未经适配的 0.11 源码副本。
- 根目录 `linux-0.11/` 的 `Makefile` 带有未提交的中文注释改动，不能作为差异审计基线。
- 本机工具链：
  - `gcc 13.3.0`
  - `ld 2.42`
  - `as 2.42`
  - `objcopy 2.42`
  - `qemu-system-i386 8.2.2`
  - `gdb 15.0.50`
  - `make`
- 缺失：`as86`、`ld86`。
- 直接构建结果：`make -C debug/linux-0.11-qemu` 在第一步 `as86 -0 -a -o boot/bootsect.o boot/bootsect.s` 失败。

### 1.2 必须遵守的边界

根据 `AGENTS.md`：

- `archive/linux-0.11`（当前对应只读原始源码）不得修改。
- 所有适配只发生在 `debug/linux-0.11-qemu/`。
- `content/` 只写文章，`website/` 只放网站代码。
- 本方案只做工具链/构建适配，不改变内核算法、数据结构和逻辑行为。

### 1.3 判断标准

适配完成后应满足：

1. `make` 能在 Ubuntu 24.04 默认工具链下成功生成 `Image`。
2. QEMU 能从软盘镜像启动到 `sh` 提示符。
3. GDB 能连接 QEMU，加载 `tools/system` 符号，在 `main`、`copy_process`、`system_call`、`do_page_fault` 等位置断点并查看源码变量。
4. 所有改动都有明确理由，并与原版可逐项 diff。

## 2. 总体策略

采用“**保留 16 位引导工具链 + 32 位内核现代化工具链 + 最小源码补丁**”的组合：

| 部分                 | 方案                                                                             | 理由                                                                                  |
| -------------------- | -------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------- |
| 16 位 bootsect/setup | 继续用 `as86 -0 -a` / `ld86 -0 -s`，安装 `bin86`                           | 引导代码语法特殊，重写为 gas 风险高且无学习收益                                       |
| 32 位内核 C 代码     | 用 `gcc -m32`                                                                  | 保留原版 C 代码结构                                                                   |
| 32 位汇编            | 用 `as --32` / `ld -m elf_i386`                                              | 现代 binutils 稳定可用                                                                |
| C/汇编符号约定       | 给 GCC 加 `-fleading-underscore`                                               | **关键决策**：保留原版汇编中的 `_current`、`_main` 等符号，避免大规模改汇编 |
| 内核可执行格式       | `ld` 产出 ELF 用于调试，`objcopy -O binary` 产出裸二进制用于 `tools/build` | 同时满足 GDB 符号和 0.11 镜像格式                                                     |
| `tools/build.c`    | 将 `GCC_HEADER` 从 1024 改为 0，并移除 a.out 头校验                            | 原始 `build.c` 假定旧的 1024 字节编译器头                                           |
| `ROOT_DEV`         | 在 `Makefile` 中设为空值，走 `build.c` 默认 `(3, 6)`                       | 现代主机没有 `/dev/hd6`，传设备路径会让 `stat()` 失败                             |
| 根文件系统           | 使用 oldlinux 的 `hdc-0.11.img`，并在 QEMU 中提供两块 IDE 盘                   | 提供 `/bin/sh`、`/etc/rc`，并确保 BIOS 报告第二块硬盘                             |
| 调试                 | QEMU `-s -S` + GDB `target remote :1234`                                     | 源码级调试体验好，适合学习                                                            |

## 3. 为什么不全改源码或只改 Makefile

- 如果只改 `Makefile`，会遗漏：
  - C 符号前导下划线差异；
  - inline asm 约束变化；
  - `tools/build.c` 对旧 a.out 头的依赖；
  - GCC 10+ 默认 `-fno-common` 导致的重复定义；
  - PIE 默认开启导致的链接格式问题。
- 如果采用第三方仓库那种“删除所有下划线”的方案，需要改 `head.s`、`system_call.s`、`page.s`、`sched.h` 等大量文件。实测某最小移植仓库与原版有约 70 个文件差异，不利于把源码当作原始教材阅读。
- 因此采用 `-fleading-underscore` 是关键：它把现代 GCC 的符号命名拉回 1991 年约定，能让绝大多数汇编和内联汇编保持原样。

## 4. 实施步骤

### 阶段 0：准备依赖与基线

安装依赖：

```bash
sudo apt install -y build-essential gcc-multilib bin86 qemu-system-x86 gdb
```

确认：

```bash
as86 -v 2>/dev/null || as86 --version 2>/dev/null || true
gcc -m32 -v 2>&1 | tail -1
```

建立基线：

```bash
cd /home/postgres/works/my-github/deepos
diff -ru archive/linux-0.11 debug/linux-0.11-qemu > debug/port-baseline.diff || true
```

该 diff 用于最终检查是否误改了内核逻辑。

### 阶段 1：引入统一构建配置

新增 `debug/linux-0.11-qemu/config.mk`，集中放工具链变量：

```make
AR		= ar
AS		= as --32
LD		= ld
LDFLAGS		= -m elf_i386 -Ttext 0x0 -e startup_32
CC		= gcc
CPP		= cpp -nostdinc -Iinclude

CFLAGS	= -g -O -m32 -std=gnu89 -fcommon \
		  -fno-pie -fno-stack-protector -fno-builtin \
		  -fleading-underscore \
		  -fno-asynchronous-unwind-tables \
		  -fomit-frame-pointer -fstrength-reduce
```

注意：统一使用 `LDFLAGS`，不要再保留旧的 `LDFLAGS = -s -x -M`。`CPP` 必须带 `-Iinclude`，否则 `make dep` 无法解析 `<linux/...>` 头文件。

说明：

- `-fleading-underscore`：保留 `_main`、`_current` 等符号，核心决策。
- `-std=gnu89`：兼容 K&R/早期 ANSI C 写法。
- `-fcommon`：兼容旧代码中大量 tentative definitions。
- `-fno-pie`：避免 Ubuntu 默认 PIE 影响裸机链接。
- `-fno-stack-protector`：禁用栈保护，避免插入未支持的运行期检查。
- `-fno-builtin`：避免 gcc 用现代内置函数替换 `memcpy` 等内核自定义实现。
- `-fno-asynchronous-unwind-tables`：阻止 GCC 13 生成 `.eh_frame`；否则 `objcopy -O binary` 会把该段带进裸内核，改变布局。
- 保留 `-fomit-frame-pointer`、`-fstrength-reduce`，它们在当前 GCC 13 下仍可用。
- 删除 `-fcombine-regs`、`-mstring-insns`，当前 GCC 13 已不支持。

顶层 `Makefile` 改为 `include config.mk`，并保留 `AS86`/`LD86` 不变。同时把 `ROOT_DEV=/dev/hd6` 改为 `ROOT_DEV=`：`build.c` 只有在收到第 5 个参数时才会 `stat()` 设备路径；现代主机通常没有 `/dev/hd6`，传路径会构建失败。置空后使用 `build.c` 内的默认值 `(3, 6)`。

### 阶段 2：调整 C 编译与链接规则

修改顶层 `Makefile`：

- `.c.s`、`.c.o` 仍使用 `$(CC) $(CFLAGS) -nostdinc -Iinclude ...`，不要丢掉 `-nostdinc -Iinclude`。
- `.s.o` 使用 `$(AS) -o $*.o $<`。
- `tools/system` 使用 `$(LD) $(LDFLAGS) ... -o tools/system`，统一用 `LDFLAGS`。
- 链接后生成 `System.map`：

```bash
nm tools/system | sort > System.map
```

不要再用原始 `gld -s -x -M` 的 a.out 语义直接产出最终镜像。

### 阶段 3：镜像拼装适配

当前 `tools/build.c` 假定 `system` 前有 1024 字节 GCC 头：

```c
#define GCC_HEADER 1024
```

现代 ELF 不符合这个假设。处理方式：

1. `ld` 先生成带符号的 `tools/system`，供 GDB 使用。
2. `objcopy -O binary -R .note -R .comment -R .eh_frame tools/system tools/kernel`。即使已在 `CFLAGS` 中禁用 unwind 表，这里仍显式移除 `.eh_frame`，双重保险。
3. 修改 `tools/build.c`：
   - `#define GCC_HEADER 0`
   - 删除或绕过 `((long *) buf)[5] != 0` 的 a.out 头校验。注意 `GCC_HEADER` 为 0 时 `read()` 不填 `buf`，该校验会读到上一次 bootsect/setup 的残留数据，必须显式跳过，不能只改宏。
4. `Image` 目标改为：

```make
tools/build boot/bootsect boot/setup tools/kernel $(ROOT_DEV) > Image
```

这样 `Image` 的布局仍是 `bootsect + setup + raw kernel`，与原始设计一致。

### 阶段 4：源码最小兼容性补丁

按“先构建、再启动、再调试”的顺序处理，每类问题单独记录。

预期问题与处理方向：

| 位置                                  | 预期问题                                                          | 处理原则                                                                                                                                                                          |
| ------------------------------------- | ----------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `include/unistd.h`、`init/main.c` | `static inline fork/pause` 与非 static 声明冲突                 | 用条件宏隔离，并给 `fork`/`pause` 加 `__attribute__((always_inline))`，必须反汇编确认没有生成 `call fork`/`call pause`                                                  |
| `include/linux/sched.h`             | `_set_base` / `_set_limit` 的 `"dx"` clobber 被 GCC 13 拒绝 | 删除无效 clobber；同时把被写入的内存操作数从 `"m"` 改为正确约束：`_set_base` 三个操作数改 `"=m"`，`_set_limit` 中被只写的 `%0` 改 `"=m"`、被读写的 `%1` 改 `"+m"` |
| `include/linux/sched.h`             | `switch_to` 的 `ljmp %0`                                      | 现代 gas 需改为 `ljmp *%0` 才表示通过内存操作数间接远跳转；这是必改项，不是可选项                                                                                               |
| `kernel/blk_drv/blk.h`              | 预处理指令兼容                                                    | 只改语法，不改设备号逻辑                                                                                                                                                          |
| 各 `.s` 文件                        | `.align` 语义变化                                               | 先不动；若启动异常，再逐项核对 `head.s`、`system_call.s` 的对齐                                                                                                               |
| 全局 C 定义                           | 重复定义                                                          | 用 `-fcommon` 解决，不逐个改源码                                                                                                                                                |
| 隐式函数声明                          | GCC 警告                                                          | 默认只警告不阻止；若影响语义再补声明                                                                                                                                              |
| 链接阶段                              | 出现 `__udivdi3`、`__ashldi3` 等 libgcc 符号                  | 当前源码似乎没有 64 位运算，风险较低；若出现，在链接命令中加入 `$(gcc -m32 -print-libgcc-file-name)`                                                                            |

严格禁止：

- 改进程调度算法；
- 改内存布局常量；
- 改系统调用号；
- 改中断处理流程；
- 为“让错误消失”而删除系统调用或功能代码。

### 阶段 5：根文件系统镜像

下载并放置：

```bash
cd debug/linux-0.11-qemu
wget http://oldlinux.org/Linux.old/bochs/linux-0.11-devel-040923.zip
unzip -j linux-0.11-devel-040923.zip '*/hdc-0.11-new.img'
mv hdc-0.11-new.img hdc-0.11.img
```

`tools/build.c` 默认根设备是 `(3, 6)`，即 `/dev/hd6`：第二块 IDE 硬盘的第一个分区。为了让 BIOS 确实报告两块硬盘，需要同时提供第一块 IDE 盘（占位即可）和第二块 IDE 盘（根文件系统）：

```bash
qemu-img create -f raw empty-hda.img 1M
```

```bash
-drive file=empty-hda.img,format=raw,if=ide,index=0 \
-drive file=hdc-0.11.img,format=raw,if=ide,index=1
```

如果只提供 `index=1` 而没有 `index=0`，SeaBIOS 可能只报告一块硬盘，使 Linux 0.11 的 `NR_HD=1`，从而 `hd6` 无效。另一种方案是把根镜像挂到第一块 IDE 盘并同步修改 `build.c` 的 `DEFAULT_MINOR_ROOT` 为 `1`，但不要只改 QEMU 参数而不改根设备号。不要混用不同来源的源码、Image 和根镜像。

### 阶段 6：QEMU 启动

推荐 Makefile 目标：

```make
start:
	qemu-system-i386 -m 16M -boot a \
	  -drive file=Image,format=raw,if=floppy \
	  -drive file=empty-hda.img,format=raw,if=ide,index=0 \
	  -drive file=hdc-0.11.img,format=raw,if=ide,index=1 \
	  -display curses
```

使用 `qemu-system-i386`，不要默认用 `qemu-system-x86_64`。
使用 `-display curses` 便于终端环境运行；图形桌面环境可去掉该参数。

启动成功标志：

```text
Linux version 0.11 ...
...
/bin/sh: 0: can't access tty; job control turned off
```

或直接出现 shell 输入提示。

### 阶段 7：GDB 调试

推荐 Makefile 目标：

```make
debug:
	qemu-system-i386 -m 16M -boot a \
	  -drive file=Image,format=raw,if=floppy \
	  -drive file=empty-hda.img,format=raw,if=ide,index=0 \
	  -drive file=hdc-0.11.img,format=raw,if=ide,index=1 \
	  -display curses -s -S
```

另一个终端：

```bash
cd debug/linux-0.11-qemu
gdb tools/system
```

GDB 命令：

```gdb
set architecture i386
set disassembly-flavor att
target remote :1234
b main
c
info registers
bt
```

可调试断点：

- `main`：内核初始化总入口；
- `mem_init`：内存初始化；
- `copy_process`：进程创建的核心函数；
- `system_call`：系统调用总入口；
- `sys_fork`：fork 系统调用入口；
- `do_page_fault`：缺页处理；
- `do_hd_request`：块设备请求。

不要对 `sys_call_table` 或 `fork` 下断点：前者是函数指针数据表，后者在该处不是普通函数。

注意：GDB 加载的必须是与当前 `Image` 同一次构建生成的 `tools/system`。

## 5. 验证清单

### 5.1 构建验证

```bash
make clean
make
```

通过标准：

- 无 `as86/ld86 command not found`；
- 无未知 GCC 选项；
- 构建输出包含 `Root device is (3, 6)`，说明 `ROOT_DEV` 已置空并走默认值；
- 生成 `boot/bootsect`、`boot/setup`、`tools/system`、`tools/kernel`、`Image`、`System.map`；
- `file tools/system` 显示 32 位 ELF；
- `file tools/kernel` 显示 raw data，且 `readelf -S tools/system | grep eh_frame` 无输出；
- `objdump -d tools/system` 中 `main` 附近没有 `call fork` / `call pause`；
- `file Image` 显示 DOS/MBR boot sector 或 raw boot image。

### 5.2 启动验证

```bash
make start
```

通过标准：

- BIOS 不报启动失败；
- 出现 `Linux version 0.11 ...`；
- 不出现 `Unable to mount root fs`；
- 最终进入 shell。

### 5.3 调试验证

```bash
make debug
gdb tools/system
```

通过标准：

- `target remote :1234` 成功；
- `b main` 能解析到符号；
- `c` 后命中断点；
- `list` 能看到 `init/main.c` 源码；
- `p` 能查看局部变量或全局结构。

### 5.4 差异审计

```bash
cd /home/postgres/works/my-github/deepos
diff -ru archive/linux-0.11 debug/linux-0.11-qemu > debug/port-after.diff
```

逐项检查 `debug/port-after.diff`，确认：

- 没有改算法；
- 没有删功能；
- 每项改动都能归入“构建配置 / 语法兼容 / 符号约定 / 镜像格式”之一。

## 6. 风险控制与回退

- 每个阶段完成后提交一次小颗粒 commit，便于定位引入问题的改动。
- 修改前用 `archive/linux-0.11` 与 `debug/linux-0.11-qemu` 生成 `debug/port-baseline.diff`；不要用带未提交注释的 `linux-0.11/` 作基线。
- 若链接失败并提示 `__udivdi3`、`__ashldi3` 等符号，按阶段 4 的表格加入 libgcc。
- 若启动失败，按以下顺序排查：
  1. `build` 输出的 `Root device is (x, y)` 是否为 `(3, 6)`；
  2. QEMU 是否同时提供 `index=0` 与 `index=1` 两块 IDE 盘，BIOS 是否报告两块硬盘；
  3. `Image` 是否包含完整的 `tools/kernel`；
  4. `tools/kernel` 第一条指令是否与 `tools/system` 的 `startup_32` 对应；
  5. GDB 在 `0x7c00` 和 `startup_32` 下断点，确认 BIOS→bootsect→head.s 的链路；
  6. 检查 `main` 是否被错误编译成 `call fork`/`call pause`；
  7. 再考虑 `.align` 语义差异。
- 不把第三方仓库的整份源码覆盖进来，只借鉴其最小补丁思路。

## 7. 最终交付物

完成后应形成：

```text
debug/
├── linux-0.11-qemu/          # 可编译、可启动、可调试的适配副本
│   ├── hdc-0.11.img          # 根文件系统镜像
│   └── empty-hda.img         # 第一块 IDE 盘的占位镜像
├── linux-0.11-qemu-modernization-plan.md
├── port-baseline.diff        # 适配前基线
├── port-after.diff           # 适配后完整差异
└── PORTING_NOTES.md          # 每项改动的理由与验证结果（实施时生成）
```

## 8. 推荐实施顺序

1. 安装 `bin86`，给 16 位引导代码保留原工具链。
2. 新增 `config.mk`，统一 `LDFLAGS`、`CPP`、`CFLAGS`，并将 `ROOT_DEV` 置空。
3. 改顶层 Makefile 与子 Makefile，保留 `-nostdinc -Iinclude`。
4. 改 `tools/build.c`，接通 `objcopy` 产出 raw kernel，跳过 a.out 头校验。
5. 逐条修 GCC 13 报错：内存约束、`ljmp *%0`、`always_inline` 等，优先用编译器选项而非改源码。
6. 放入 `hdc-0.11.img` 与空的 `empty-hda.img`，用 `make start` 启动。
7. 用 `make debug` 验证源码级调试，并检查 `main` 没有变成 `call fork`/`call pause`。
8. 用 `archive/linux-0.11` 生成 `port-after.diff` 和 `PORTING_NOTES.md`，完成学习闭环。
