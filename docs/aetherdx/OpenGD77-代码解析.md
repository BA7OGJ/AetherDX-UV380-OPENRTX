<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenGD77 代码解析

> 面向 AetherDX / OpenRTX（UV380）的只读参考分析留痕。
>
> 参考仓库：`D:\tyt uv380\opengd77-ref\OpenGD77`（`main` 分支，commit `b843c1f`，2022-05-19）
>
> 目标工作区：`D:\tyt uv380\openrtx\OpenRTX`（分析快照：2026-12-15）
>
> 分析方式：静态阅读源码与仓库资料；**未编译、未运行、未修改参考仓库源码、未提交 git**。
>
> 重要范围说明：OpenGD77 仓库 `README.md:6-9` 说明原作者已恢复开发，但新版本代码未再公开到 GitHub。本报告的所有“没有/只有”结论**仅针对当前快照 `b843c1f`**，不能外推到 opengd77.com 上更新的、非公开源码。本文只做文档级分析，不复制 OpenGD77 代码。
>
> 引用约定：`firmware/...`、`docs/...`、`tools/...` 指参考仓库中的相对路径；`openrtx/...`、`platform/...` 指目标工作区（AetherDX/OpenRTX）中的相对路径。为节省篇幅，同一段/表格中首次给出完整路径后，后续可能在同一文件内使用短文件名或 `:行号` 续写；附录 A 给出关键文件的完整路径索引。

<a id="tldr"></a>
## 0. 结论速览

| # | 结论 | 关键依据 |
|---|---|---|
| 1 | OpenGD77 面向 GD-77 / GD-77S / DM-1801 / RD-5R，MCU 是 NXP MK22FN512，射频芯片是 AT1846S，DMR 基带/声码器芯片是 HR-C6000。**它不是 UV380 固件**。 | `README.md:2`、`firmware/Makefile:16-32`、`firmware/source/hardware/HR-C6000.c:285` |
| 2 | **OpenGD77 没有彩色主题/调色板设置。** LCD 是单色 UC1701（GD-77 等 128×64，RD-5R 128×48），界面里叫 “Colour/显示颜色模式” 的选项实际只是**正常/反色显示**（`BIT_INVERSE_VIDEO`）。除此之外是背光模式、亮度、对比度。 | `firmware/include/hardware/UC1701.h:60-69`、`firmware/include/functions/settings.h:49`、`firmware/source/user_interface/menuDisplayOptions.c:162-165`、`docs/OpenGD77_User_Guide_CN.md:930-934` |
| 3 | 当前快照中 **没有 APRS / AX.25 / AFSK1200 实现**，固件、工具、脚本均无对应文件；文档里唯一出现的 “APRS” 是 Brandmeister 的 APRS 栏目（用于 DMR 别名显示），不是 APRS 协议。 | 全仓库检索结果；`docs/OpenGD77_User_Guide_CN.md:471` |
| 4 | 许可证实际是 **GPL-2.0（LICENSE 文本）**，多数源码头又写 “version 2 or any later version”；同时 README 加了 “仅限业余/教育、禁止商业用途” 的附加限制，并复用了原厂固件的 AMBE 二进制块。**不适合直接复制代码**，更不能复制 codec 二进制块。 | `LICENCE:1-2`、`README.md:52-53`、`firmware/readme.md:1-3`、`firmware/source/functions/settings.c:5-8`、`README.md:9`、`firmware/linkerdata/readme.txt:1-2` |
| 5 | 构建系统是 **GCC Makefile + 一个 MCUXpresso/Eclipse 工程**。固件源码是 **C + 汇编，不是 C++/C 混用**；Makefile 注释虽提到 `.cpp`，但没有 `.cpp` 编译规则，仓库内也没有 `.cpp` 文件。 | `firmware/Makefile:35`、`firmware/Makefile:245-253`、仓库 `.cpp` 检索为空 |
| 6 | 当前快照**无法按原样完整构建**：缺 `codec_bin_section_1/2.bin`，且 `OZERO_SOURCES` 引用了不存在的 `EPL003.c`。另外 codec 二进制的生成器依赖已失效的下载地址。 | `firmware/Makefile:59`、`firmware/source/dmr_codec/codec_bin.S:18-22`、`BUILD.md:29-35`、`firmware/linkerdata/` 文件列表 |
| 7 | 对 AetherDX 最实际的结论：**主题必须自研**（UV380 目标屏是 160×128 RGB565 彩色屏；分析期间目标工作区已出现 AetherDX 自研的 `THEME_AETHER_BWP` 实现，方向一致），**APRS 接收解码也必须自己做**（OpenGD77 没有现成实现）；OpenGD77 只在菜单组织、设置编辑、语音提示队列、Codeplug 缓存/校验等**架构思路**上有参考价值。 | `platform/targets/MD-UV3x0/hwconfig.h:53-58`、`openrtx/include/protocols/APRS/`、`openrtx/include/core/settings.h:52-59` |

<a id="toc"></a>
## 目录

- [0. 结论速览](#tldr)
- [1. 顶层目录组成与职责](#sec1)
- [2. 构建系统](#sec2)
- [3. firmware 分层与核心流程](#sec3)
- [4. UI、显示与主题核实](#sec4)
- [5. APRS 检索与 AetherDX 对比](#sec5)
- [6. 可借鉴/分离清单](#sec6)
- [7. 许可证说明与兼容性](#sec7)
- [8. 给 AetherDX 的实施建议](#sec8)
- [附录 A：关键文件索引](#appendix-a)
- [附录 B：检索与核对记录](#appendix-b)

---

<a id="sec1"></a>
## 1. 顶层目录组成与职责

### 1.1 规模与定位

统计口径：当前仓库工作树，不含 `.git`。

| 目录 | 文件数 | 体积 | 主要内容 | 可复用性判断 |
|---|---:|---:|---|---|
| `ComTool/` | 14 | 0.08 MB | C# WinForms 串口工具；按钮触发 Flash/EEPROM 扇区读写；`ComTool/ComTool/FormMain.cs:141` 的 `prepare_sector`、`:160` 的 `send_data`、`:180` 的 `write_sector` | **仅参考协议**。从源码看它是内存/扇区级读写工具，不是完整 CPS 的 Codeplug 语义编辑器 |
| `ComTool_Binary/` | 3 | 0.04 MB | 预编译 `ComTool.exe`、许可证、说明 | 仅作已编译参考，不必使用 |
| `docs/` | 133 | 82.03 MB | 中英文用户指南、芯片数据手册（AT1846S、HR-C6000/C7000、MK22、UC1701、W25Q80、AT24C512 等）、DMR TS 102 361 规范、codec 文档、界面图片 | **高价值资料**，可作为芯片/DMR 协议查证来源；不是代码 |
| `firmware/` | 315 | 9.67 MB | 完整固件（C + 少量汇编）、MCUXpresso 工程文件、Makefile、链接脚本、NXP SDK、FreeRTOS、USB 栈 | **核心只读参考**。代码不能直接搬（硬件/RTOS/许可证） |
| `firmware_binaries/` | 3 | 0.04 MB | 只有 `firmware.txt`（变更记录）、`LICENCE`、`readme.md`，**没有 `.sgl`/`.bin` 固件** | 仅用于版本历史参考 |
| `Linux/` | 3 | 约 0 MB | Arch/Fedora/Ubuntu 的 udev 规则（`Linux/etc/udev/rules.d/.../99-gd77.rules`） | 仅参考 USB 权限配置思路，与 OpenRTX 无关 |
| `OpenGD77CommDriver/` | 2 | 6.11 MB | `install_OpenGD77_comm_driver.bat` + `wdi-simple.exe`，安装 Windows CDC 虚拟串口驱动 | 不适用 |
| `tools/` | 108 | 17.16 MB | `bin2sgl`（C 和 C#）、`firmware_loader`（C#，含 LibUsbDotNet/Newtonsoft）、`codec_dat_files_creator`（C 源码）、`font_tools`（UC1701 字体转换）、`compiled_versions`、`patched_bootloaders`、Python 固件加载/截屏脚本 | 仅参考格式/工具思路；`bin2sgl`、codec 提取器均与 GD-77 强绑定 |
| 根目录 | 3 | — | `BUILD.md`、`LICENCE`、`README.md` | 说明与许可证 |

### 1.2 各目录说明

**ComTool**：目标是把一个会被 OpenGD77 占用的地址空间按扇区读写，用于备份/恢复 Flash 与 EEPROM。`FormMain.cs` 中实现的是 `prepare_sector`、`send_data`、`write_sector` 一类原始事务（`ComTool/ComTool/FormMain.cs:141-193`），而不是频道、区域、联系人的结构化编辑。真正的 Codeplug 语义编辑需要外部 CPS 或自行解析。

**ComTool_Binary**：与 ComTool 对应的预编译可执行文件，便于不安装 VS 直接使用。

**docs**：82 MB 主要是 PDF 和图片。对 AetherDX 有用的部分：

- `docs/data_sheets/AT1846S/`、`docs/data_sheets/C6000/`、`docs/data_sheets/C7000/`
- `docs/data_sheets/MK22/`（MK22 参考手册）
- `docs/data_sheets/UC1701_datasheet.pdf`（单色 LCD 控制器）
- `docs/technical_documents/dmr/TS 102 361-1..4.pdf`
- `docs/technical_documents/codec/`（MELP/IMBE 等声码器资料）
- 用户指南 `docs/OpenGD77_User_Guide_CN.md`、`docs/OpenGD77_User_Guide.md`

**firmware**：主工程。顶层包含 `Makefile`、`.cproject`、`.project`、`LICENCE`、`readme.md`，以及 `board/`、`drivers/`、`device/`、`CMSIS/`、`startup/`、`amazon-freertos/`、`osa/`、`source/`、`include/`、`usb/`、`linkerdata/`、`linkerscripts/`、`tools/`。源码为 C + 汇编，没有 C++。

**firmware_binaries**：只是变更记录和许可文本，`firmware.txt` 记录了 V0.3.x 的修改；仓库里没有可用固件二进制。

**Linux**：udev 规则，让普通用户获得 GD-77 USB 设备权限，配合 Python 加载/截屏工具使用。

**OpenGD77CommDriver**：Windows 驱动安装辅助，不属于固件逻辑。

**tools**：

- `tools/bin2sgl/bin2sgl/Program.cs`、`tools/bin2sgl/bin2sgl/bin2sgl.c`：给 `firmware.bin` 加上头部并加密为 `.sgl`；`Program.cs:1-3` 明确写明 “prepending the header and encrypting the binary”。
- `tools/firmware_loader/`：基于 LibUsbDotNet 的 Windows 固件加载器。
- `tools/codec_dat_files_creator/codec_dat_files_creator.c` 与 `firmware/linkerdata/codec_dat_files_creator.exe`：从原厂固件提取/解密两个 codec 二进制段。
- `tools/font_tools/`：UC1701 点阵字体生成工具，与单色屏绑定。
- `tools/Python/ScreenGrabber/gd-77_screen_grabber.py`：利用 CPS 协议的显示缓冲访问进行截屏。
- `tools/patched_bootloaders/`、`tools/compiled_versions/`：预置的引导/编译器产物。

---

<a id="sec2"></a>
## 2. 构建系统

### 2.1 两种入口

当前代码树同时存在两种构建方式：

1. **MCUXpresso/Eclipse**：`firmware/.project`、`firmware/.cproject`，说明文档 `BUILD.md:1-16` 要求安装 MCUXpresso IDE 与 NXP MK22 SDK，然后在 IDE 里 Clean/Build，输出到 `Debug_<radio>`。
2. **GNU Make + arm-none-eabi-gcc**：`firmware/Makefile`。文件开头给出构建方式（`firmware/Makefile:1-6`）：

```sh
cd firmware
mkdir build
cd build
make -f ../Makefile -j8 RADIO=GD77
```

Makefile 的源路径、链接脚本、工具路径全部是相对 **build 子目录** 的（如 `../source/...`、`../linkerscripts/...`、`../tools/bin2sgl`），所以不能直接在 `firmware/` 目录执行 `make`。

### 2.2 目标与产物

`RADIO` 选择平台和输出名（`firmware/Makefile:9-32`）：

| RADIO | 平台宏 | SGL 输出 |
|---|---|---|
| `GD77`（默认） | `PLATFORM_GD77` | `OpenGD77.sgl` |
| `GD77s` | `PLATFORM_GD77S` | `OpenGD77S.sgl` |
| `DM1801` | `PLATFORM_DM1801` | `OpenDM1801.sgl` |
| `RD5R` | `PLATFORM_RD5R` | `OpenDM5R.sgl` |

构建流程（`firmware/Makefile:225-238`）：

1. 编译所有对象到 `bin/`；
2. 用 newlib 链接 `bin/firmware.axf`；
3. `arm-none-eabi-size` 打印尺寸；
4. `arm-none-eabi-objcopy -O binary` 生成 `bin/firmware.bin`；
5. 调用 `../tools/bin2sgl` 加上头部并加密，生成 `bin/firmware.sgl`；
6. 重命名成 `bin/OpenGD77.sgl` 等目标文件。

> 结论：直接交付给官方升级工具的最终产物是 **`.sgl`**；`.axf`/`.bin` 是中间产物。

### 2.3 工具链与编译选项

| 项目 | 取值 | 依据 |
|---|---|---|
| 编译器/汇编/objcopy/size | `arm-none-eabi-gcc/as/objcopy/size` | `firmware/Makefile:220-223` |
| 内核 | Cortex-M4，`-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb` | `firmware/Makefile:208-214` |
| 优化 | 全局 `-Os`；`OZERO_SOURCES` 单独 `-O0` | `firmware/Makefile:148`、`:240-243` |
| 警告/段 | `-Wall -ffunction-sections -fdata-sections -ffreestanding -fno-builtin -fmerge-constants` | `firmware/Makefile:177-180` |
| 链接 | `-nostdlib -Xlinker --gc-sections -Xlinker --sort-section=alignment -T $(LINKERSCRIPT)` | `firmware/Makefile:212-214` |
| 调试 | 默认 `DEBUG := 1`，追加 `-DDEBUG -g3` | `firmware/Makefile:131-136` |
| 标准库 | 默认 `REDLIB=0`，走 newlib（`__NEWLIB_H__`）；`REDLIB=1` 才切 redlib | `firmware/Makefile:182-190` |
| 宏 | `PLATFORM_*`、`CPU_MK22FN512VLL12_cm4`、`SDK_OS_FREE_RTOS`、`FSL_RTOS_FREE_RTOS`、`__MCUXPRESSO`、`GITVERSION` 等 | `firmware/Makefile:16-32`、`:113-125`、`:142` |

**C/C++ 混用核实**：

- Makefile 的注释确实写了 “both .s, .c and .cpp”（`firmware/Makefile:35`），但实际规则只有 `%.o: %.s` 和 `%.o: %.c`（`firmware/Makefile:245-253`），没有 `.cpp` 规则。
- 整个仓库未发现 `.cpp` 文件；固件是 **C + 汇编**，主机工具是 **C#、C、Python**。
- 固件使用 C99 指定初始化器（例：`firmware/source/main.c:244`）以及 C11 `_Generic`（`firmware/include/functions/settings.h:201-240` 的 `settingsSet`/`settingsIncrement`/`settingsDecrement`）。Makefile **没有显式 `-std=`**，依赖工具链默认标准；换成较老的 arm-none-eabi-gcc 可能遇到 `_Generic` 支持问题。

**`OZERO_SOURCES`**（`firmware/Makefile:51-64`）包含 `firmware/source/main.c`、`firmware.c`、`sound.c`、`firmware/source/hardware/UC1701_transfer.c`、`SPI_Flash.c`、`codec.c`、`i2s.c`、`fsl_dspi.c`、SEGGER RTT 等，单独用 `-O0`。其中软件 SPI 文件开头明确警告不要开优化（`firmware/source/hardware/UC1701_transfer.c:27-33`），这是固定时序需要，不代表可移植设计。

### 2.4 源集合与链接脚本

- 应用源码：`firmware/source/` 下各子目录的 `.c` 加上 `dmr_codec/codec_bin.S`（`firmware/Makefile:37-49`）。
- 设备/OS：`board/*.c`、`device/system_MK22F51212.c`、`startup/*.c`；FreeRTOS 源码与 `heap_4.c`、`port.c`、`fsl_tickless_systick.c`（`firmware/Makefile:156-173`）。
- NXP SDK 驱动与 USB 协议栈：`firmware/drivers/*.c`、`firmware/usb/**/*.c`、`firmware/osa/usb_osa_freertos.c`（`firmware/Makefile:81-89`）。
- 默认链接脚本是 `firmware/linkerscripts/firmware_newlib.ld`（`firmware/Makefile:182-190`）；redlib 路径才是 `firmware.ld`。

**内存布局**（`firmware/linkerscripts/firmware_memory.ld:5-19`）：

| 区域 | 起始 | 大小 | 用途 |
|---|---|---|---|
| `PROGRAM_FLASH` | `0x00004000` | `0x7B800` | 应用 Flash；从 0x4000 开始，给引导区和 CPU UUID 留空间 |
| `SRAM_UPPER` | `0x20000000` | 64 KB | 主 RAM |
| `SRAM_LOWER` | `0x1FFF0000` | 64 KB | 第二块 RAM（MK22 的 RAM2） |

关键段（`firmware/linkerscripts/firmware_newlib.ld`）：

- 向量/启动代码在 `.text_start`，入口是 `ResetISR`（`firmware/linkerscripts/firmware_newlib.ld:8-46`）。
- `.codec_bin_section_1` 被**固定**到 `0x4400`；`.codec_bin_section_2` 被**固定**到 `0x50000`（`firmware/linkerscripts/firmware_newlib.ld:41-46`、`:107-112`）。这两个地址与 `firmware/include/dmr_codec/codec.h:30-32` 中的 AMBE 函数固定地址相配合。
- `codec_bin.S` 只是对两个外部二进制文件做 `.incbin`（`firmware/source/dmr_codec/codec_bin.S:18-22`）。
- `.heap` 和 `.stack` 各预留 `0x1000`，栈定位在 `SRAM_LOWER` 顶端（`firmware/linkerscripts/firmware_newlib.ld:155-178`）。
- 启动入口 `firmware/source/firmware.c:33-40` 设置 `SCB->VTOR = 0x4000`，调用 `BOARD_BootClockHSRUN()`（118 MHz），再进入 `mainTaskInit()`。

### 2.5 构建前提与已知阻塞点

| 问题 | 说明 | 依据 |
|---|---|---|
| 缺少 codec 二进制段 | `codec_bin_section_1.bin`、`codec_bin_section_2.bin` 不存在于 `firmware/linkerdata/`。必须先由 `codec_dat_files_creator.exe` 生成，或从别处取得 | `firmware/source/dmr_codec/codec_bin.S:18-22`、`firmware/linkerdata/readme.txt:1-2` |
| codec 生成器下载源已失效 | `BUILD.md` 明确提示该工具原下载地址的仓库已不存在；没有 `.bin` 就无法构建 | `BUILD.md:31-35` |
| `EPL003.c` 缺失 | `OZERO_SOURCES` 引用了 `../source/hardware/EPL003.c`（`firmware/Makefile:59`），但 `firmware/source/hardware/` 中没有该文件 | `firmware/Makefile:51-64`、目录文件列表 |
| `include/codec` 不存在 | `INCLUDE_DIRS` 有 `-I../include/codec`（`firmware/Makefile:103`），但对应目录不存在；目前只影响包含路径 | 目录检查 |
| Release 构建被源码禁止 | `#ifdef NDEBUG` 直接 `#error`，要求 Debug/Clean 重新编译 | `firmware/source/main.c:35-38` |
| 构建文档与 Makefile 并存 | `BUILD.md` 描述 MCUXpresso，Makefile 是 GCC；两者是两套入口，不要混用产物目录 | `BUILD.md:37-47`、`firmware/Makefile:1-6` |
| codec 二进制不可再分发 | 原厂固件 codec 的复用导致生成固件的可分发性存疑 | `README.md:9`、`firmware/linkerdata/readme.txt:1-2` |

### 2.6 CPS、ComTool 与固件的关系

- OpenGD77 的 USB 是 **CDC ACM 虚拟串口**（`firmware/source/usb/usb_com.c`、`firmware/source/usb/virtual_com.c`）。默认 `settingsUsbMode = USB_MODE_CPS`（`firmware/source/functions/settings.c:49`）。
- 在 CPS 模式下，固件解析主机的读写命令，支持访问区（`firmware/source/usb/usb_com.c:68`）：

```c
enum CPS_ACCESS_AREA {
    CPS_ACCESS_FLASH = 1,
    CPS_ACCESS_EEPROM = 2,
    CPS_ACCESS_MCU_ROM = 5,
    CPS_ACCESS_DISPLAY_BUFFER = 6,
    CPS_ACCESS_WAV_BUFFER = 7,
    CPS_COMPRESS_AND_ACCESS_AMBE_BUFFER = 8
};
```

- `tick_com_request()` 在 CPS 模式处理请求；若收到 `0xE0`（MMDVM 帧起始）且 `hotspotType != OFF`，会切换到热点模式并打开 `UI_HOTSPOT_MODE`（`firmware/source/usb/usb_com.c:43-65`）。
- CPS 命令实现位于 `cpsHandleReadCommand()` / `cpsHandleWriteCommand()`（`firmware/source/usb/usb_com.c:70`、`:132`）；`firmware/source/user_interface/uiCPS.c` 是 CPS 模式对应的 UI 屏与屏幕输出命令处理（`firmware/source/user_interface/uiCPS.c:38-96`）。
- `ComTool` 正是这套 CPS 协议的“裸地址”客户端：按扇区读写 Flash/EEPROM。它不依赖 Codeplug 结构体，因此与“完整 CPS”的语义编辑是两回事。
- 代码中**没有动态插件加载器**：菜单函数是编译期静态表（`firmware/source/user_interface/menuSystem.c:88-122`），Codeplug 是外部存储中的结构化数据（见 3.5）。用户所说的 “CPS/代码插件结构” 更接近 **Codeplug 数据结构 + 菜单功能表**，不是 `.so`/动态插件。

---

<a id="sec3"></a>
## 3. firmware 分层与核心流程

### 3.1 目录分层

注意：`hardware`、`functions`、`user_interface`、`io/display`、`hotspot` 等实际位于 `firmware/source/` 下，而对应的头文件位于 `firmware/include/` 下；顶层并没有单独的 `firmware/hardware/`。`tools` 在 `firmware/tools/` 与仓库顶层 `tools/` 两处。

| 目录 | 职责 | 关键文件 |
|---|---|---|
| `firmware/board/` | MK22 MCU 时钟初始化 | `firmware/board/clock_config.c`、`clock_config.h` |
| `firmware/drivers/` | NXP SDK 外设驱动（ADC/DAC/DSPI/EDMA/FTM/GPIO/I2C/PIT/PMC/PORT/RCM/SAI/SMC/WDOG 等） | `firmware/drivers/fsl_*.c`，如 `fsl_gpio.h:1-7` 为 BSD-3-Clause |
| `firmware/device/` | MK22F51212 寄存器与系统文件 | `firmware/device/MK22F51212.h`、`system_MK22F51212.c` |
| `firmware/CMSIS/` | ARM CMSIS 核心头文件 | `firmware/CMSIS/core_cm4.h`（Apache-2.0，`:1-20`） |
| `firmware/startup/` | 启动/异常向量 | `firmware/startup/startup_mk22f51212.c` |
| `firmware/amazon-freertos/` | FreeRTOS 内核与 portable 层 | `firmware/amazon-freertos/FreeRTOS/*.c`；许可证：`firmware/amazon-freertos/license/LICENSE`（MIT） |
| `firmware/osa/` | USB 协议栈的操作系统抽象 | `firmware/osa/usb_osa_freertos.c`、`usb_osa.h` |
| `firmware/source/` | 应用主入口、RTOS 任务、功能模块 | `firmware/source/main.c`、`firmware/source/firmware.c` |
| `firmware/source/hardware/` | 板级硬件芯片访问 | `firmware/source/hardware/AT1846S.c`、`firmware/source/hardware/HR-C6000.c`、`EEPROM.c`、`SPI_Flash.c`、`firmware/source/hardware/UC1701.c`、`firmware/source/hardware/UC1701_transfer.c` |
| `firmware/source/functions/` | 系统功能：收发机、Codeplug、设置、声音、语音、VOX、校准、节拍、省电 | `firmware/source/functions/trx.c`、`firmware/source/functions/codeplug.c`、`firmware/source/functions/settings.c`、`sound.c`、`firmware/source/functions/voicePrompts.c`、`vox.c`、`calibration.c`、`ticks.c`、`rxPowerSaving.c` |
| `firmware/source/interfaces/` | MCU 外设二次封装 | `adc.c`、`dac.c`、`i2c.c`、`i2s.c`、`spi.c`、`gpio.c`、`pit.c`、`wdog.c`、`clockManager.c` |
| `firmware/source/io/` | 人机输入/输出：按键、键盘、LED、编码开关、显示初始化与背光 | `buttons.c`、`keyboard.c`、`LEDs.c`、`rotary_switch.c`、`firmware/source/io/display.c` |
| `firmware/source/user_interface/` | 菜单、主界面、设置页面、语言、各类屏幕 | `firmware/source/user_interface/menuSystem.c`、`firmware/source/user_interface/menuDisplayOptions.c`、`firmware/source/user_interface/menuOptions.c`、`firmware/source/user_interface/menuSoundOptions.c`、`uiVFOMode.c`、`firmware/source/user_interface/uiChannelMode.c`、`uiUtilities.c`、`menuChannelDetails.c` |
| `firmware/source/hotspot/` | DMR 帧处理 + MMDVM 串口协议热点模式 | `firmware/source/hotspot/uiHotspot.c`、`BPTC19696.c`、`Hamming.c`、`RS129.c`、`DMRLC.c`、`DMRFullLC.c`、`DMRShortLC.c`、`firmware/source/hotspot/DMRSlotType.c`、`DMREmbeddedData.c`、`CRC.c`、`QR1676.c` |
| `firmware/source/usb/` | USB CDC 虚拟串口、CPS 命令、MMDVM 数据通道 | `usb_com.c`、`virtual_com.c`、`usb_device_descriptor.c` |
| `firmware/source/dmr_codec/` | AMBE 编解码包装与 mbelib ECC 辅助 | `codec.c`、`mbelib.c`、`codec_bin.S` |
| `firmware/source/SeggerRTT/` | SEGGER RTT 调试输出 | `RTT/`、`Syscalls/`；许可证 `firmware/source/SeggerRTT/License.txt` |
| `firmware/include/` | 与 `source/` 镜像的头文件；15 种语言表 | `functions/*.h`、`hardware/*.h`、`user_interface/*.h`、`user_interface/languages/*.h` |
| `firmware/linkerscripts/` | Flash/RAM 布局与库组 | `firmware_newlib.ld`、`firmware_memory.ld`、`firmware_library_newlib.ld` |
| `firmware/linkerdata/` | 外部 codec 二进制段的放置与生成工具 | `codec_dat_files_creator.exe`、`readme.txt` |
| `firmware/tools/` | 预编译 `bin2sgl`、`FirmwareLoader` 等，供 Makefile 后处理调用 | `firmware/tools/bin2sgl`、`FirmwareLoader` |

### 3.2 启动、主循环与 RTOS 任务

**启动链**：

1. `firmware/source/firmware.c:33-40`：`main()` → `SCB->VTOR = 0x4000` → `BOARD_BootClockHSRUN()` → `mainTaskInit()`。
2. `firmware/source/main.c:54-65`：创建 `mainTask`，然后 `vTaskStartScheduler()`。
3. `mainTask` 的初始化段（`firmware/source/main.c:249-410`）：
   - 时钟、SPI、I2S、ADC、DAC、I2C、GPIO、按键、LED、键盘、编码开关；
   - 读设置（若上电按 SK2 则恢复默认设置）；
   - `displayInit(settingsIsOptionBitSet(BIT_INVERSE_VIDEO))`（`firmware/source/main.c:282-283`）；
   - 初始化 SPI Flash、校准数据、AT1846S、HR-C6000、VOX、PIT；
   - 低电检测、创建 HR-C6000 任务、创建看门狗、创建蜂鸣任务、初始化 Codeplug/语言/语音缓存；
   - `menuSystemInit()`、切换到 Run 模式、USB 设备初始化；
   - 进入主循环（`firmware/source/main.c:420-1124`）。

**任务表**：

| 任务 | 创建位置 | 栈 | 优先级 | 职责 |
|---|---|---:|---:|---|
| `mainTask` | `firmware/source/main.c:54-65` | 5000/4 words（约 1250 words） | 6 | 主循环：10 ms 节拍、按键/按钮/编码器事件、USB CPS 请求、菜单 tick、蜂鸣、VOX、电池/背光、语音提示、关机 |
| `fw_hrc6000_task` | `firmware/source/hardware/HR-C6000.c:1359-1367` | 5000/4 words | 4 | 数字模式时按 10 ms 节拍调用 `tick_HR_C6000()` |
| `soundBeepTask` | `firmware/source/functions/sound.c:181-195` | 1000/4 words | 5 | 蜂鸣/提示音 |
| `fw_watchdog_task` | `firmware/source/interfaces/wdog.c:139-145` | 1000/4 words | 5 | 看门狗与电池电压监测 |

- FreeRTOS 配置在 `firmware/include/FreeRTOSConfig.h`；Makefile 选 `heap_4.c`、`port.c`、`fsl_tickless_systick.c`（`firmware/Makefile:169-173`）。
- 主循环用 `timer_maintask` 做 10 ms 标志（`firmware/source/main.c:422-424`）；每次循环末尾 `vTaskDelay(0)` 让出 CPU（`firmware/source/main.c:1123`）。
- PIT 每毫秒 10 个计数（`firmware/source/functions/ticks.c:22`），`timer_maintask`/`timer_hrc6000task` 在 `firmware/source/interfaces/pit.c:57-69` 递减。`timer callbacks` 最多 8 个（`firmware/source/functions/ticks.c:31-32`），由 `handleTimerCallbacks()` 在主任务中执行（`:39-56`）。
- 任务间主要通过全局变量 + `taskENTER_CRITICAL()`/`taskEXIT_CRITICAL()` 共享状态，不是消息队列式架构。

**关机与低电**：

- 正常关机走 `UI_POWER_OFF` 菜单，最终 `powerOffFinalStage()`（`firmware/source/main.c:91-142`）：退出发射、恢复过滤设置、`settingsSaveSettings(true)`、关背光、断保活电源、进入死循环。
- 低电阈值在 `firmware/source/main.c:1001-1045` 附近处理，并有 `LOW_BATTERY_WARNING_VOLTAGE_DIFFERENTIAL`、`CUTOFF_VOLTAGE_*` 宏（`firmware/source/main.c:49-52`）。

### 3.3 射频与声码器

**射频硬件访问**：

| 芯片/模块 | 接口与驱动 | 关键函数/行号 |
|---|---|---|
| AT1846S（FM/DMR 模拟前端） | I2C，3 字节寄存器事务 | `firmware/source/hardware/AT1846S.c:182` `AT1846Init`、`:207` `AT1846Postinit`、`:259` 带掩码写、`:285` `AT1846SReadReg2byte`、`:340` `AT1846SWriteReg2byte` |
| HR-C6000（DMR 基带/声码器接口） | 自定义 SPI，分页寄存器 | `firmware/source/hardware/HR-C6000.c:285` `HRC6000_init`、`:1307-1314` `init_digital_DMR_RX`、`:1432` `tick_HR_C6000`、`:467` `PORTC_IRQHandler` |
| 收发控制 | GPIO/DAC/AT1846 寄存器 | `firmware/source/functions/trx.c:593` `trxSetFrequency`、`:762` `trxActivateRx`、`:809` `trxActivateTx`、`:928` `trxSetPowerFromLevel` |
| 频段/模式/CC/TS | 状态与寄存器 | `firmware/include/functions/trx.h:54-58`、`:109-112`；`firmware/source/functions/trx.c:1153-1172` |

`trxSetFrequency()` 直接操作 `currentChannelData`、频段、DMR DMO/RMO 模式和 AT1846S 寄存器序列（`firmware/source/functions/trx.c:593-705`）。**没有 OpenRTX 那种 `radio_*` 驱动接口层**，板级与协议状态耦合较深。

**AMBE 声码器**：

- `firmware/include/dmr_codec/codec.h:30-32` 写死三个入口地址：

```c
#define AMBE_DECODE     0x00054319
#define AMBE_ENCODE     0x00053E70
#define AMBE_ENCODE_ECC 0x00054228
```

- `codec.c` 用内联汇编 `BL` 到这些绝对地址（`firmware/source/dmr_codec/codec.c:54-116` 解码、`:118-201` 编码）。
- 这些地址对应 `firmware/linkerdata/` 中两个由原厂固件提取的二进制段；`codec_bin.S` 把它们放进 `.codec_bin_section_1/2`，链接脚本将段固定在 `0x4400`/`0x50000`。
- `mbelib.c` 只负责 AMBE 的 Golay/ECC/解交织辅助（`firmware/source/dmr_codec/mbelib.c:292` 的 `prepare_framedata` 等），**不是完整的开源声码器**。
- 结论：这部分是 OpenGD77 最不可移植的模块。它既依赖 MK22 的绝对地址，又依赖原厂二进制；UV380/AetherDX 无法复用。

### 3.4 DMR 协议栈

需要区分两条路径：

**A. 普通 DMR 模式**

- DMR 的物理层/时隙和 AMBE 编解码主要由 HR-C6000 硬件及其原厂 codec 承担。
- MCU 负责：初始化 HR-C6000（`firmware/source/hardware/HR-C6000.c:285`）、配置 DMR RX/TX 寄存器（`:1307-1314`、`:1464-1466`）、在中断中读取状态（`:467`）、在 `tick_HR_C6000()` 中推进发送/接收状态机（`:1432`），以及解析收到的 LC/呼叫信息并做 CC/TS/目标过滤。
- 相关状态枚举在 `firmware/include/hardware/HR-C6000.h:44-48`（`DMR_STATE_IDLE`、`RX_1/2`、`TX_START_1..5`、唤醒状态等）。
- 过滤设置：`dmrDestinationFilter`、`dmrCaptureTimeout`、`dmrCcTsFilter`（`firmware/include/functions/settings.h:92-94`）。`firmware/include/functions/settings.h:108-136` 定义目标过滤/CC-TS 过滤/模拟过滤枚举。
- 定时器/中断：`firmware/source/hardware/HR-C6000.c:467` 的 `PORTC_IRQHandler` 处理接收/发送中断；`fw_hrc6000_task` 每 10 ms 运行 tick。

**B. 热点模式（MMDVM 串口桥）**

- `firmware/source/hotspot/uiHotspot.c` 实现 MMDVM 串口协议（帧起始 `0xE0`，`GET_VERSION`、`GET_STATUS`、`SET_CONFIG`、`SET_MODE`、`SET_FREQ`、`DMR_DATA1/2`、`DMR_SHORTLC` 等，`firmware/source/hotspot/uiHotspot.c:81-136`）。
- 为了把射频帧转成 MMDVM 帧，热点模式在 MCU 软件里实现了 DMR 帧协议：
  - `BPTC19696.c`：BPTC(196,96) 编解码
  - `Hamming.c`：Hamming(15,11)、Hamming(13,9)、Hamming(16,11)、Hamming(17,12) 等
  - `RS129.c`：RS(12,9) 校验
  - `QR1676.c`：QR(16,7,6) 编码
  - `CRC.c`：CCITT-16/5-bit CRC
  - `DMRLC.c` / `DMRFullLC.c` / `DMRShortLC.c`：LC/Full LC/Short LC
  - `firmware/source/hotspot/DMRSlotType.c`：色码 + 数据类型
  - `DMREmbeddedData.c`：嵌入数据
- 这些文件来自 MMDVM/MMDVM_HS（头文件署名 Ian Wraith、Jonathan Naylor G4KLX、Andy CA6JAU；GPL-2.0-or-later，例 `firmware/source/hotspot/BPTC19696.c:2-10`）。
- **实际支持的模式只有 IDLE、DMR、CWID、POCSAG**：`setConfig()` 和 `setMode()` 的 switch 只看这四种（`firmware/source/hotspot/uiHotspot.c:1858-1864`、`:1917-1923`）；`GET_STATUS` 也把 DMR/POCSAG 置为可用（`:1805`）。源码里虽然有 D-STAR/YSF/P25/NXDN 的常量，但没有实现。
- 热点状态机在 `hotspotStateMachine()`（`firmware/source/hotspot/uiHotspot.c:1434`）和请求分发 `handleHotspotRequest()`（`:2247`）；`setFreq()`、`setConfig()`、`setMode()` 分别在 `:1714`、`:1842`、`:1905`。

**结论**：OpenGD77 的 DMR 栈不是“纯软件、可跨硬件移植”的 DMR 协议栈；普通模式依赖 HR-C6000 与原厂 AMBE 二进制，热点模式是 MMDVM 兼容的 DMR/CWID/POCSAG 桥接实现。AetherDX 若将来做 DMR，需要先解决 AMBE 声码器的合法实现，不能照搬这两个部分。

### 3.5 CPS / Codeplug 数据结构

**没有动态“代码插件”**。Codeplug 是存放在 EEPROM/SPI Flash 中的结构化数据，菜单是编译进固件的函数指针表。

结构体（`firmware/include/functions/codeplug.h`）：

| 结构/数据 | 大小/限制 | 依据 |
|---|---|---|
| Zone | 原版 48 B、OpenGD77 扩展 176 B、结构体 184 B；最多 250 个 | `firmware/include/functions/codeplug.h:38-40`、`firmware/source/functions/codeplug.c:34` |
| Channel | 存储 56 B，结构体 57 B；最多 1024 个，分 8 个 bank，每 bank 128 个 | `firmware/include/functions/codeplug.h:43-44`、`:69-72` |
| Contact | 存储 24 B，结构体 28 B；1..1024 | `firmware/include/functions/codeplug.h:51-52`、`:64-65` |
| DTMF Contact | 32 B；1..32 | `firmware/include/functions/codeplug.h:55`、`:74-75` |
| RX Group List | 80 B；最多 76 个；每列表 32 个 TG | `firmware/include/functions/codeplug.h:48`、`:67`、`:150-152` |
| General Settings | 40 B | `firmware/include/functions/codeplug.h:58` |
| DTMF Signalling | 120 B | `firmware/include/functions/codeplug.h:61` |
| Zone/Channel/Contact/RXGroup 等结构体 | 见头文件 | `firmware/include/functions/codeplug.h:102-246` |

**存储布局**（`firmware/source/functions/codeplug.c:29-76`）：

- Zone 扩展区：`0x8000` 起；Zone 使用位图：`0x8010`；扩展 Zone 列表：`0x8030`。
- 频道：EEPROM `0x3790`、Flash `0x7B1C0`（Header 分别为 `0x3780`、`0x7B1B0`）；按能力走两套区域，EEPROM 与 Flash 均可能保存频道。
- 联系人/DTMF/用户信息：`0x87620`（Flash 联系人）、`0x02F88`（DTMF）、`0x00E8`（用户 DMR ID）、`0x00E0`（用户呼号/General Settings）。
- RX Group：`0x8D620`（长度表）、`0x8D6A0`（列表）。
- 开机图/开机音等自定义内容：`0x7518` 起；`settingsEraseCustomContent()` 直接擦除 SPI Flash 第 0 个 4 KB 扇区（`firmware/source/functions/settings.c:322-326`）。

**读缓存与写回**：

- 联系人/频道/Zone 查询有 RAM 缓存，放在链接脚本的 `.data.$RAM2` 段，变量包括 `codeplugContactsCache`、`codeplugRXGroupCache`、`codeplugAllChannelsCache` 等（`firmware/source/functions/codeplug.c:103-108`）。
- 读频道可能走 EEPROM 或 Flash：`codeplugChannelGetDataWithOffsetAndLengthForIndex()`（`firmware/source/functions/codeplug.c:451-472`）按索引选择。
- 写回走 `EEPROM_Write()` 或 `SPI_Flash_write()`（`firmware/source/functions/codeplug.c:499-572`）；写 Flash 前需要读整 4 KB 扇区到 `SPI_Flash_sectorbuffer`，修改后再擦除并逐页写回（如 `firmware/source/functions/codeplug.c:537-572`、`:1027-1062`）。
- `codeplugInitCaches()` 在启动时调用（`firmware/source/main.c:353`），建立联系人/DTMF/频道等缓存。
- `codeplugGetDeviceInfo()`/`firmware/source/functions/settings.c:108-135` 还会校验 CPS 写入的频段上下限，只有全部合法才采用；这是一个值得借鉴的“外部数据边界校验”点。

**CPS 与 Codeplug 的关系**：

- CPS 协议只是对上述地址的直接读写（见 2.6），Codeplug 的结构解释由固件（`firmware/source/functions/codeplug.c`）和外部 CPS 各自完成。
- `ComTool` 能用，是因为它知道地址/扇区，不解析结构体。做人机修改时，固件用结构体 + 缓存做语义访问。

### 3.6 设置持久化（`nonVolatileSettings`）

**定义**：`firmware/source/functions/settings.c:43` 定义全局 `settingsStruct_t nonVolatileSettings`；结构体在 `firmware/include/functions/settings.h:58-106`。

**存储**：

- 基地址 `0x6000`（EEPROM），魔数 `0x475C`（`firmware/source/functions/settings.c:29-30`）。
- 启动时 `EEPROM_Read(0x6000, &nonVolatileSettings, sizeof(...))`；读失败或魔数不符则 `settingsRestoreDefaultSettings()`（`firmware/source/functions/settings.c:81-93`）。
- 保存时整个结构体写入：`EEPROM_Write(0x6000, (uint8_t *)&nonVolatileSettings, sizeof(settingsStruct_t))`（`firmware/source/functions/settings.c:71`）。
- **没有版本号/字段迁移机制**，只有魔数；结构一旦重排/插字段，老用户配置会按错位字节解释。
- VFO 频道数据不在该结构体内，而是单独存在 Codeplug 区域；`settingsSaveSettings(true)` 会先调用 `codeplugSetVFO_ChannelData()` 再把 VFO 写入 EEPROM（`firmware/source/functions/settings.c:57-79`）。

**字段与访问**：

- 位域选项包含 `BIT_INVERSE_VIDEO`、`BIT_PTT_LATCH`、`BIT_BATTERY_VOLTAGE_IN_HEADER` 等（`firmware/include/functions/settings.h:47-56`、`:71`）。
- `settingsSet()`、`settingsIncrement()`、`settingsDecrement()` 用 C11 `_Generic` 按类型分发（`firmware/include/functions/settings.h:201-240`），最终调用 `settingsSet*`/`settingsInc*`/`settingsDec*`，并 `settingsSetDirty()`（`firmware/source/functions/settings.c:329-470`）。
- `settingsRestoreDefaultSettings()` 对平台差异用 `#if defined(PLATFORM_*)` 设置默认值（`firmware/source/functions/settings.c:178-306`）。
- 注意：`settingsSaveIfNeeded()` 的实现主体被 `#if defined(PLATFORM_RD5R)` 包住（`firmware/source/functions/settings.c:480-493`）；在 GD-77/DM-1801 等平台从源码看它是空的。常规保存发生在关机流程 `settingsSaveSettings(true)`（`firmware/source/main.c:121`）。这一点与 AetherDX 应立即/可靠落盘的需求不同，不能直接照搬其“脏标记 + 延时写”策略。

**对 AetherDX 的提示**：

- OpenRTX 的 `struct settings` 也是持久化结构，项目规则要求新字段**追加到末尾**；OpenGD77 的魔数 + 整结构写入方式反而更脆弱。
- 菜单里修改设置时，OpenGD77 会在进入时保存 `originalNonVolatileSettings` 快照，按 RED 取消时逐项恢复（`firmware/source/user_interface/menuDisplayOptions.c:62-65`、`:329-381`）。这是值得借鉴的**交互模式**，不是存储格式。

### 3.7 语言与语音提示

**语言表**：

- `firmware/include/user_interface/uiLocalisation.h:21-24`：日文构建时 `NUM_LANGUAGES = 2`，否则 15。
- 语言文件位于 `firmware/include/user_interface/languages/`，如 `firmware/include/user_interface/languages/english.h`、`spanish.h` 等；每个文件都定义一个初始化结构，字段顺序必须与 `firmware/include/user_interface/uiLocalisation.h` 的 `LANGUAGE_NAME` 结构一致。
- 关键约束（`firmware/include/user_interface/uiLocalisation.h:31-38`、`:59-62`）：**不得重排字符串表**，因为菜单和语音提示都通过指针算术/偏移来访问。`voicePromptsAppendLanguageString()` 直接用 `languageStringAdd - &currentLanguage->LANGUAGE_NAME` 计算索引（`firmware/source/functions/voicePrompts.c:244-251`）。这会导致“加字段必须全语言同步”的耦合。
- 菜单名称映射在 `firmware/include/user_interface/uiLocalisation.h:29-57`；例如 `display_options` 是第 10 个菜单名。

**语音提示**：

- 提示枚举：`firmware/include/functions/voicePrompts.h:21-74`，包含数字/字母/单位/模式等固定词，再加语言字符串。
- 运行方式：
  - 外部 SPI Flash 的 `0xE0000` 处有 `magic`、`version`、`TOC`（256 项）和 AMBE 帧数据（头文件 `firmware/include/functions/voicePrompts.h:78`；实现 `firmware/source/functions/voicePrompts.c:38-39`）。
  - `voicePromptsCacheInit()` 从 Flash 读 TOC 并校验 magic/version（`firmware/source/functions/voicePrompts.c:66-81`）；未加载时强制退回 beep 模式（`:76-80`）。
  - `voicePromptsAppendPrompt()`、`voicePromptsAppendString()`、`voicePromptsAppendLanguageString()` 拼装序列（`:166-251`）；`voicePromptsPlay()` 开始播放（`:253-277`）。
  - `voicePromptsTick()` 每 27 字节取一帧 AMBE，调用 `codecDecode()` 并填入音频缓冲（`:91-122`）；`firmware/source/functions/voicePrompts.c:47` 的 `ambeData` 缓冲区放在 `.data.$RAM2`。
- 语音提示数据**不在源码仓库中**（需要从设备 Flash 或单独数据文件获得）；函数也依赖 AMBE codec。因此只能借鉴“按短语拼装 + 缓存表 + 播放状态机”的形式，不能复制数据或编解码实现。
- 固件中还包含 `PROMPT_*` 与 `audioPromptMode`（beep/voice 等级）的联动；`audioPromptMode` 是 `settingsStruct_t` 字段（`firmware/include/functions/settings.h:103`），相关枚举在 `firmware/include/functions/settings.h:138-146`。

### 3.8 菜单系统

- **菜单功能表**：`menuFunctions[]` 在 `firmware/source/user_interface/menuSystem.c:88-122`，每项是 `{函数指针, lastItemIndex}`；菜单编号枚举在 `firmware/include/user_interface/menuSystem.h:188-224`，**两者必须严格对应**（`firmware/source/user_interface/menuSystem.c:42-49` 的注释强调）。
- **菜单栈**：`menuDataGlobal.controlData.stack[16]`（`firmware/include/user_interface/menuSystem.h:88-93`），最多 16 层；`menuSystemPushNewMenu()`、`menuSystemPopPreviousMenu()` 等（`firmware/source/user_interface/menuSystem.c:174-226`）。
- **每屏最多显示 3 项**：`MENU_MAX_DISPLAYED_ENTRIES = 3`（`firmware/include/user_interface/menuSystem.h:28`）；`menuDisplayEntry()` 负责绘制当前项/高亮（`firmware/source/user_interface/menuSystem.c:392-403`）。
- **接口形态**：每个菜单是一个 `menuStatus_t func(uiEvent_t *ev, bool isFirstRun)`：
  - `isFirstRun` 时初始化并绘制；
  - 之后每次 `menuSystemCallCurrentMenuTick(&ev)` 调用，处理事件（`firmware/source/user_interface/menuSystem.c:283-294`）。
- **列表菜单复用**：`firmware/source/user_interface/menuDisplayMenuList.c` 通过 `menuDataGlobal.data[currentMenuNumber]->items` 读取静态列表（`firmware/source/user_interface/menuDisplayMenuList.c:28-42`），主菜单条目在 `firmware/source/user_interface/menuSystem.c:351-371`（12 项）。
- **设置页模板**（选项菜单）：
  - 每个模块一个 `enum`（例 `firmware/source/user_interface/menuDisplayOptions.c:48-51`、`firmware/source/user_interface/menuOptions.c:30-39`、`firmware/source/user_interface/menuSoundOptions.c:29-31`）；
  - `i = -1..1` 三行绘制，左列标签、右列值/单位，并同步语音提示（`firmware/source/user_interface/menuDisplayOptions.c:92-267`）；
  - 左右键修改值，Green 保存/退出，Red 取消并恢复进入前快照（`firmware/source/user_interface/menuDisplayOptions.c:321-381`、`:402-588`）；
  - `QuickKey` 机制：SK2 + 数字保存“快捷菜单/快捷功能”，编码在 16 位值中（`firmware/include/user_interface/menuSystem.h:227-244`）。
- **对 AetherDX 的参考**：其“设置页快照—取消恢复”、三行列表、语音提示与值变化联动、菜单项 enum 表驱动都值得在 OpenRTX 的 UI 状态机里以适合自身的方式重做；但 OpenGD77 用函数指针表 + 全局单例状态，和 OpenRTX 的 `ui_state`/`menu` 结构不同，直接移植成本高且许可证不合适。

### 3.9 USB/CPS、工具与固件发布

- NXP USB 设备栈 + CDC ACM：`firmware/usb/device/...`、`firmware/source/usb/usb_com.c`、`virtual_com.c`、`usb_device_descriptor.c`。
- CPS 与热点共用 USB：见 2.6。热点模式使用 MMDVM 串口帧，USB 收到 `0xE0` 后切换。
- `firmware/source/user_interface/uiCPS.c` 的 `uiCPSUpdate()` 支持从 CPS 侧控制 UI 屏：清缓冲、打印、渲染、背光、红/绿灯（`firmware/source/user_interface/uiCPS.c:62-96`；命令枚举在 `firmware/include/user_interface/menuSystem.h:48-57`）。这说明 CPS 不仅读写存储，也能驱动屏幕输出。
- `tools` 侧围绕同一套协议提供固件加载（`.sgl` 的 USB HID 引导加载）、截屏、字体转换和 codec 提取。
- 对 AetherDX：OpenRTX 已有自己的 USB/串口工具和固件格式，不需要复用 OpenGD77 的 CPS 协议；仅可作为“CPS 能读写哪些区域”的对照资料。

---

<a id="sec4"></a>
## 4. UI、显示与主题核实

### 4.1 显示硬件：单色 UC1701

**控制器与尺寸**：

- `firmware/include/hardware/UC1701.h:60-69`：GD-77/DM-1801/等 `DISPLAY_SIZE_Y = 64`，`DISPLAY_SIZE_X = 128`；RD-5R 为 48 行。128×64 单色。
- `firmware/source/hardware/UC1701.c:46`：`uint8_t screenBuf[1024]`，即 128×64 的 1 bit/像素帧缓冲（64×128/8 = 1024）。
- 所有绘图 API 的颜色参数都是 `bool color`（`firmware/include/hardware/UC1701.h:82-109`），例如 `ucSetPixel(int16_t x, int16_t y, bool color)`、`ucFillRect(..., bool isInverted)`、`ucPrintCore(..., bool isInverted)`。
- 像素写入是置位/清零位（`firmware/source/hardware/UC1701.c:55-74`），不是 RGB 写入。

**刷新**：

- `ucRenderRows()` 是软件 SPI 逐行写 LCD 控制器（`firmware/source/hardware/UC1701_transfer.c:57-103`），`ucRender()` 渲染全部行（`firmware/source/hardware/UC1701.c:78-80`）。
- LCD 数据通过 GPIO 位操作模拟 SPI，文件明确要求不要开启优化（`firmware/source/hardware/UC1701_transfer.c:27-33`）。

### 4.2 反色设置（`BIT_INVERSE_VIDEO`）的完整链路

1. 设置位定义：`firmware/include/functions/settings.h:49`：`BIT_INVERSE_VIDEO = (1 << 0)`。
2. 启动时根据设置初始化显示：`firmware/source/main.c:282-283`：
   `displayInit(settingsIsOptionBitSet(BIT_INVERSE_VIDEO));`
3. `displayInit()` 调用 `ucBegin(isInverseColour)`（`firmware/source/io/display.c:28-47`）。
4. `ucBegin()` 根据参数发送 `0xA7`（黑底白点）或 `0xA4`（白底黑点）命令（`firmware/source/hardware/UC1701_transfer.c:148-180`，特别是 `:166-173`）。
5. 运行中切换：`ucSetInverseVideo()` 发送 `0xA7`/`0xA4`（`firmware/source/hardware/UC1701_transfer.c:127-146`）。
6. 显示选项菜单中的“Colour/显示颜色模式”：
   - 菜单项枚举 `DISPLAY_MENU_COLOUR_INVERT`（`firmware/source/user_interface/menuDisplayOptions.c:48-51`）；
   - 显示值：`settingsIsOptionBitSet(BIT_INVERSE_VIDEO) ? colour_invert : colour_normal`（`:162-165`）；
   - 右/左键调用 `setDisplayInvert(true/false)`（`:458-460`、`:553-555`）；
   - `setDisplayInvert()` 更新位并调用 `displayInit()` 完整重配（`:653-662`）；
   - Red 取消时也会恢复并调用 `displayInit()`（`:339-343`）。
7. 语言表：`firmware/include/user_interface/languages/english.h:120-121` 中 `colour_invert = "Invert"`、`colour_normal = "Normal"`；`:165` 中 `display_background_colour = "Colour"`。

**用户文档明确说明**：

- `docs/OpenGD77_User_Guide_CN.md:930-934`：“显示颜色模式（Colour mode）……设置为反色或正常。反色为背景黑色，字母白色；正常为背景白色，字母黑色。……本功能并不能做到和 MD760 黑色液晶版本完全相同的效果，因为黑色液晶版本使用了与普通正常 LCD 不同的屏幕，因此其黑色背景色是原生的。”
- 英文版：`docs/OpenGD77_User_Guide.md:1223-1225`：“This option allows for Normal or inverse colour display.”

**结论**：这里的 “Colour” 是**单色屏的黑白反色**，不是 RGB 配色/主题。

### 4.3 显示选项菜单（`firmware/source/user_interface/menuDisplayOptions.c`）

菜单枚举（`firmware/source/user_interface/menuDisplayOptions.c:48-51`）：

```c
enum DISPLAY_MENU_LIST {
    DISPLAY_MENU_BRIGHTNESS = 0,
    DISPLAY_MENU_BRIGHTNESS_OFF,
    DISPLAY_MENU_CONTRAST,
    DISPLAY_MENU_BACKLIGHT_MODE,
    DISPLAY_MENU_TIMEOUT,
    DISPLAY_MENU_COLOUR_INVERT,
    DISPLAY_MENU_CONTACT_DISPLAY_ORDER,
    DISPLAY_MENU_CONTACT_DISPLAY_SPLIT_CONTACT,
    DISPLAY_BATTERY_UNIT_IN_HEADER,
    DISPLAY_EXTENDED_INFOS,
    DISPLAY_ALL_LEDS_ENABLED,
    NUM_DISPLAY_MENU_ITEMS
};
```

对应功能：

| 项 | 实现/含义 | 可能值/范围 | 依据 |
|---|---|---|---|
| Brightness | 背光亮度（PWM 或 GPIO，视平台宏） | 0..100% | `firmware/source/user_interface/menuDisplayOptions.c:121-123`、`firmware/source/io/display.c:49-70` |
| Min bright | 背光“熄灭”时的最低亮度 | 0..100% | `firmware/source/user_interface/menuDisplayOptions.c:125-127` |
| Contrast | LCD 对比度（UC1701 电子体积命令） | GD-77 5..30，RD-5R 0..10 | `firmware/source/user_interface/menuDisplayOptions.c:33-39`、`firmware/source/hardware/UC1701_transfer.c:182-192` |
| Mode | 背光模式 Auto/Squelch/Manual/Buttons/None | 枚举 | `firmware/source/user_interface/menuDisplayOptions.c:133-139`、`firmware/include/functions/settings.h:28` |
| Timeout | 背光超时 | 0..30 s，0=不超时 | `firmware/source/user_interface/menuDisplayOptions.c:140-161` |
| Colour | **反色/正常二选一** | Normal / Invert | `firmware/source/user_interface/menuDisplayOptions.c:162-165` |
| Priority order | DMR 联系人显示优先级 | 4 种固定字符串 | `firmware/source/user_interface/menuDisplayOptions.c:46`、`:166-169` |
| Contact split | 联系人显示单行/两行/自动 | 3 种 | `firmware/source/user_interface/menuDisplayOptions.c:170-175` |
| Battery | 顶栏显示电池电压或百分比 | V / % | `firmware/source/user_interface/menuDisplayOptions.c:177-188` |
| Extended infos | 扩展信息（TS/功率/两者） | Off/TS/PWR/Both | `firmware/source/user_interface/menuDisplayOptions.c:190-195` |
| LEDs | 所有 LED 开关 | On/Off | `firmware/source/user_interface/menuDisplayOptions.c:197-199` |

没有“主题”“调色板”“背景色值”“前景色值”项。

### 4.4 背光与对比度不是颜色

- 背光控制：`firmware/source/io/display.c:49-70` 的 `displayEnableBacklight()`，在有 `DISPLAY_LED_PWM` 时按 `displayBacklightPercentage` 设置占空比，否则只是 GPIO 开/关；`firmware/source/io/display.c:72-96` 读取背光状态。
- 对比度：`firmware/source/hardware/UC1701_transfer.c:182-192` 发送 `0x81` + `displayContrast`。
- 屏休眠：`ucSetDisplayPowerMode()` 用 `0xAE/0xA5`（sleep）与 `0xA7/0xA4` + `0xAF`（wake）（`firmware/source/hardware/UC1701_transfer.c:197-233`）。
- 这些都不改变像素颜色，只改变单色屏的亮度/反相。

### 4.5 “colour/theme” 全面检索结论

对 `firmware/` 全目录（C/H 文件）：

- `theme`、`palette`、`displayColour`、`colourTheme` 等关键词：**无匹配**。
- `colour`/`color` 的匹配主要分三类，均不是彩色 UI 主题：
  1. **DMR 色码（colour code）**：如 `firmware/source/hotspot/uiHotspot.c:155` 的 `colorCode`、`firmware/source/hotspot/DMRSlotType.c:256-277` 的 `colorCode` 参数、`firmware/source/user_interface/uiChannelMode.c` 中的 `rxColor/txColor`。这是 DMR 的 0..15 色码，与屏幕显示无关。
  2. **单色反色/高亮（invertColour）**：如 `firmware/source/user_interface/menuLastHeard.c:107` 的 `bool invertColour`，`ucPrintCore(..., bool isInverted)` 的布尔参数；不是 RGB。
  3. **语言字符串**：`colour_invert`/`colour_normal`/`display_background_colour`（`firmware/include/user_interface/languages/english.h:120-121`、`:165`），语义是反色/正常。
- `firmware/source/user_interface/menuDisplayOptions.c:203-204` 有一条注释 “workaround for non standard format of line for colour display”。但该行只是字符串格式拼接（`snprintf(buf, ..., "%s:%s", ...)`），周边没有 `color_t`、RGB565、调色板或彩色驱动；全仓库也没有彩色字体/彩色绘图接口。**不能据此判断存在彩色主题实现**。
- 固件中也没有类似 OpenRTX `color_t` 的 RGB 颜色类型；所有 UI 绘制最终落到 `bool` 像素。

### 4.6 与 AetherDX/OpenRTX 的差别

- OpenRTX 的 MD-UV380 目标配置：

```c
// platform/targets/MD-UV3x0/hwconfig.h:53-58
#define CONFIG_SCREEN_WIDTH 160
#define CONFIG_SCREEN_HEIGHT 128
#define CONFIG_PIX_FMT_RGB565
```

- OpenRTX 的图形层本来就有 `color_t`（RGBA 8 bit/通道，`openrtx/include/core/graphics.h:57-64`）和 RGB565 转换路径（`openrtx/src/core/graphics.c:99-106`）。
- 分析期间目标工作区已出现 AetherDX 自研主题实现：`struct theme_palette`/`themes[THEME_NUM]` 在 `openrtx/src/ui/default/ui.c:311-344`，颜色变量在 `:346-352`，由 `ui_applyTheme()`（`:365-378`）切换；`openrtx/include/core/settings.h:52-59` 定义 `enum theme`（含 `THEME_AETHER_BWP`），`:118` 有 `theme` 字段，`:149` 默认 `THEME_CLASSIC`。这是 AetherDX 自研实现，不是从 OpenGD77 移植。
- 因此：
  - OpenGD77 的 **“Colour” 选项不是彩色主题**，不能拿来做蓝粉白主题；
  - AetherDX 的 UV380 屏是 **160×128 RGB565 彩色屏**，主题在 OpenRTX 的 `color_t`/UI 层自行实现；
  - OpenGD77 的 **反色/对比度/背光** 是单色 LCD 的功能，和 RGB 主题也不是同一个层次。

> 对用户记忆的核实：OpenGD77 快照里确实有 “Colour mode/显示颜色模式”，但它**只切换黑白反色**；没有“蓝/粉/白”之类的彩色主题设置。若记忆来自更新的、未公开源码的 OpenGD77 版本，本仓库无法证实。参考仓库 `README.md:6-9` 明确说明新版本代码未公开发布。

---

<a id="sec5"></a>
## 5. APRS：检索结果与 AetherDX 对比

### 5.1 OpenGD77 当前快照没有 APRS

检索范围与结果（不编译、只静态检索）：

- `firmware/` 下所有 `.c`/`.h`：检索 `APRS`、`aprs`、`AX.25`、`AFSK`、`afsk`：**无匹配**。
- 仓库内文件名包含 `aprs`、`ax25`、`afsk`：**无匹配**。
- 整个仓库（排除 `.git`）仅用户指南里出现 “APRS”，而且是 Brandmeister Self care 页面的 APRS 栏目用于 DMR 别名数据（`docs/OpenGD77_User_Guide_CN.md:471`、`docs/OpenGD77_User_Guide.md:579`），不是 APRS 协议栈。
- 结论：**OpenGD77 快照没有 APRS/AX.25/AFSK 发送、接收、设置、显示或相关工具。** AetherDX 的 APRS 功能不能从它“搬”。

### 5.2 AetherDX 当前已有的 APRS 协议文件（分析快照）

> 说明：目标工作区在分析期间持续变动（APRS、主题等），下表按静态阅读时工作树内容列出；后续可能已提交或继续修改，行号可能变化。

| 文件 | 角色 | 当前能力/边界 |
|---|---|---|
| `openrtx/include/protocols/APRS/Afsk1200.hpp`（`Afsk1200`，`:31-85`） | AFSK1200 **调制器** | 生成 Bell 202（1200/2200 Hz）音频样本；NRZI；`start()`/`sample()`/`stop()`；注释明确“modulator”和“driven by caller”。**不含解调** |
| `openrtx/src/protocols/APRS/Afsk1200.cpp` | 调制器实现 | `sample()` 输出音频样本；被 `OpMode_FM` 的发射路径调用 |
| `openrtx/include/protocols/APRS/Ax25Frame.hpp`（`:31` `ax25Fcs`、`:42-137` `Ax25Frame`） | AX.25 帧编码 + FCS | 支持设置目的/源/中继地址、UI 帧信息字段、HDLC 编码（flags + bit stuffing）；**只有编码 `encode()`，没有解码/解帧** |
| `openrtx/src/protocols/APRS/Ax25Frame.cpp` | FCS / 编码实现 | 提供 CRC-16/X.25 与 UI 帧编码 |
| `openrtx/include/protocols/APRS/AprsBeacon.hpp`（`:35-76`）、`AprsBeacon.cpp` | APRS 状态/位置信标构建与请求队列 | `buildStatusBeacon()`、`buildPositionBeacon()`、`requestBeacon()`/`takeBeaconRequest()`；通过 C 包装 `aprs_requestBeacon()` |
| `openrtx/include/protocols/APRS/aprs_beacon.h`（`:17-45`） | C 接口与设置枚举 | `APRS_MAX_COMMENT_LEN`、`APRS_BEACON_INTERVAL_COUNT`、`enum AprsPath`、`aprs_requestBeacon()` |
| `openrtx/include/protocols/APRS/aprs_rx_store.h`（`:18-65`）、`openrtx/src/protocols/APRS/aprs_rx_store.c` | 接收包存储（分析快照新增） | 环形保存最近 4 条 `aprsRxRecord`（source/info/经纬度）；**只存储，不做解调/解帧/解析** |
| `openrtx/include/core/settings.h`（当前快照 APRS 字段 `:111-117`、默认值 `:142-148`） | APRS 设置项 | `aprsSsid`、`aprsBeaconInterval`、`aprsPath`、`aprsRxEnabled`、`aprsComment`；受 `CONFIG_APRS` 保护 |
| `openrtx/src/rtx/OpMode_FM.cpp` | APRS 发射集成 | 在 FM OpMode 的状态机中取 `beaconRequest`、构造信标、调用 `toneGen_afskStart()`（当前快照 `:161`、`:234`、`:244`、`:278`） |
| `openrtx/src/ui/default/ui.c`、`ui_menu.c`、`ui_default.h` | APRS 设置/接收查看 UI | APRS 菜单页与 `MENU_APRS_RX` 查看页（设置项包括 SSID/Comment/Beacon/Path/RX/Send/Last） |

**协议文件本身能看出的接收缺口**：

- `Afsk1200` 是发射调制器，`sample()` 只产生音频；没有 AFSK 解调、符号时钟恢复、载波检测。
- `Ax25Frame` 只有 FCS 计算与 `encode()`；没有 HDLC flag 检测、位去填充、CRC 校验后的帧解码、地址/控制/PID 解析。
- `AprsBeacon` 只构建信标；没有 APRS 信息字段解析（位置、状态等）。
- `aprs_rx_store` 是展示/存储层，不是协议解码层。
- 因此即使 UI 已经有 `MENU_APRS_RX` 和“接收解码开关”的设置，**接收信号链仍需要新增**：解调 → HDLC 解帧 → AX.25 解码 → APRS 信息解析 → `aprsRxRecord` 入库 → UI 显示。

### 5.3 对比结论

| 维度 | OpenGD77 | AetherDX |
|---|---|---|
| APRS 发送 | 无 | 已有（`Afsk1200` + `Ax25Frame` + `AprsBeacon` + `OpMode_FM`） |
| APRS 接收 | 无 | 仅有存储/设置/UI 骨架，协议接收解码待实现（按协议文件快照判断） |
| APRS 设置 | 无 | 已有 SSID、间隔、路径、接收开关、注释（`firmware/include/functions/settings.h`、UI） |
| 可参考代码 | 0 | 使用现有 TX 代码的 FCS/帧格式和 AFSK 常量，但 RX 需新建 |
| 结论 | **OpenGD77 无可用 APRS 实现** | 继续在 OpenRTX 自己的协议层实现接收 |

---

<a id="sec6"></a>
## 6. 可借鉴/分离清单

以下按“值得借鉴的具体点 → 关键文件 → 不宜直接搬用的原因”列出。**所有借鉴都应是理解设计后重写，而不是复制代码/数据**（原因见第 7 节）。

| 模块 | 可借鉴的具体点 | 关键文件/行号 | 不建议直接搬用的原因 | 优先级 |
|---|---|---|---|---|
| 菜单与设置页组织 | 三行滚动列表；每屏一个 `(isFirstRun, event)` 函数；进入时快照设置、RED 取消逐项恢复；左右键改值 + 语音读数；每屏独立 enum 描述项目 | `firmware/source/user_interface/menuSystem.c:25-294`、`firmware/source/user_interface/menuDisplayOptions.c:53-381`、`firmware/include/user_interface/menuSystem.h:188-224` | 依赖全局单例 `menuDataGlobal`、16 层固定栈、指针算术语言表；与 OpenRTX 的 `ui_state`/菜单枚举架构不同；GPL 条件复杂 | 高（思路） |
| 设置的输入校验与边界 | CPS 频段上下限全部检查后才采用；设置值范围在菜单层限制；进入/退出菜单的修改快照 | `firmware/source/functions/settings.c:108-135`、`firmware/source/user_interface/menuDisplayOptions.c:329-381`、`:402-588` | 校验依赖设备频段宏；存储方式（EEPROM 整结构写入）不适用 | 高（思路） |
| 语音提示编排 | 用“固定提示词 + 语言字符串”拼成序列；外部 Flash 的 TOC + 缓存校验；播放状态机由节拍驱动 | `firmware/source/functions/voicePrompts.c:66-122`、`:166-277`、`firmware/include/functions/voicePrompts.h:21-91` | 数据是 AMBE 帧，依赖原厂 codec；Flash 地址 `0xE0000`/27 字节帧格式是设备专属；语言表用指针算术 | 中（仅编排思路） |
| Codeplug/数据缓存 | 按需加载 + RAM 缓存的 Codeplug API；Flash 读-改-擦-写流程；对“CPS 数据”做边界校验 | `firmware/source/functions/codeplug.c:103-108`、`:451-572`、`firmware/include/functions/codeplug.h:102-246` | 存储地址、结构体大小、字节序、容量限制是 GD-77/DM-1801 专属；OpenRTX 使用自己的 CPS/NVM 模型 | 中（思路） |
| 射频寄存器访问 | AT1846S 的 3 字节 I2C 事务、掩码更新；HR-C6000 的分页 SPI 接口和 DMR 初始化序列；RX/TX 切换时对 PA/DAC/寄存器的时序处理 | `firmware/source/hardware/AT1846S.c:259-348`、`firmware/source/hardware/HR-C6000.c:285`、`:1307-1314`、`firmware/source/functions/trx.c:593-807` | OpenRTX 已有 UV380 的 `platform/drivers/baseband/AT1846S_UV3x0.cpp`、`HR_C6000_UV3x0.cpp`、`radio_UV3x0.cpp`；OpenGD77 序列与板级引脚/校准/天线开关强耦合；DMR 还缺声码器 | 低（仅查证/对照） |
| 显示驱动抽象 | 行级刷新 `ucRenderRows`；硬件反色/对比度/睡眠命令；背光与显示内容解耦 | `firmware/source/hardware/UC1701_transfer.c:57-233`、`firmware/source/io/display.c:28-96`、`firmware/source/hardware/UC1701.c:46-80` | 1 bpp 帧缓冲、4 线软件 SPI、UC1701 单色控制器；AetherDX 是 RGB565 彩色屏，不能套用 | 低（仅反色/背光分层思路） |
| 电源管理/低电 | 电池电压迟滞、低电定时提醒、ECO 省电状态、看门狗任务、关机前保存设置 | `firmware/source/main.c:49-52`、`:91-142`、`:1001-1045`；`firmware/source/functions/rxPowerSaving.c`；`firmware/source/interfaces/wdog.c` | 既有硬件 ADC/电源芯片时序；OpenRTX 有自己的电池/RTOS 电源管理；OpenGD77 关机写 EEPROM 的策略不可靠 | 低 |
| 按键/事件 | 统一事件结构（key/button/rotary/function）；短按/长按/超长按事件；按键锁定；QuickKey 编码 | `firmware/include/user_interface/menuSystem.h:39-78`、`:227-244`；`firmware/source/io/keyboard.c`、`buttons.c` | 直接复制会和 OpenRTX 的键盘 FSM 冲突；事件优先级/去抖参数是板级调校结果 | 低-中（事件分类思路） |
| DMR 协议栈 | 普通 DMR 的 HR-C6000 驱动方式、CC/TS 过滤、呼叫状态机；热点模式的 DMR FEC 协议（BPTC/Hamming/RS129/LC/嵌入数据）和 MMDVM 帧格式 | `firmware/source/hardware/HR-C6000.c`；`firmware/source/hotspot/*.c`；`firmware/source/hotspot/uiHotspot.c:81-136` | 普通 DMR 依赖原厂 AMBE 二进制；热点 DMR 代码来自 MMDVM；OpenRTX 目前没有合法 AMBE 实现；且与 AetherDX 当前 APRS 主题任务无关 | 低（未来 DMR 再看） |
| USB/CPS 工具 | 八个 CPS 访问区、CPS 显示缓冲/AMBE 缓冲访问、MMDVM 与 CPS 共用 CDC 的切换 | `firmware/source/usb/usb_com.c:43-130`、`firmware/source/user_interface/uiCPS.c:38-96` | OpenRTX 有自身 USB/串口工具，协议不兼容；仅作协议设计参考 | 低 |
| 语言/本地化 | 多语言字符串表与菜单名映射、语音提示字符串索引 | `firmware/include/user_interface/uiLocalisation.h:21-62`、`languages/*.h` | 通过指针差计算索引，要求严格顺序；OpenRTX 已有 `ui_strings.h`/`stringsTable_t` 的追加式约束，应沿用 OpenRTX 规则 | 低（约束思路） |

**不建议借鉴的模块**：

- AMBE 二进制 codec、任何从原厂固件提取的段、voice prompt 的 AMBE 数据；
- GD-77 专属的 Codeplug 二进制布局、CPS 地址映射、`bin2sgl` 加密格式；
- 1 bpp 的 UC1701 绘制/反色实现（对 UV380 彩色屏不适用）；
- 依赖 `PLATFORM_GD77/DM1801/RD5R` 的引脚、校准、电源时序和平台默认值。

**推荐“消化”方式**：

1. 先读接口层/数据流，再读实现；在 AetherDX 侧用空实现+单元测试复现行为，不复制源码。
2. 对每个想借鉴的点，记录“问题—约束—AetherDX 方案”三列，而不是记录 OpenGD77 代码片段。
3. 涉及协议/寄存器值时，用文档和 OpenRTX 现有驱动交叉验证（`docs/data_sheets/`、`platform/drivers/`），不直接抄注释或常量。

---

<a id="sec7"></a>
## 7. 许可证说明与兼容性

### 7.1 许可证逐项核对

| 文件/组件 | 声明 | 依据 |
|---|---|---|
| 根 `LICENCE` | GNU GPL Version 2（仅 v2 文本） | `LICENCE:1-2` |
| README 的许可说明 | “licensed under the GPL v2 … intended for Amateur Radio and educational use only” | `README.md:52-53` |
| `firmware/readme.md` | “GPL v2 … amateur and educational use only … commercial purposes strictly forbidden” | `firmware/readme.md:1-3` |
| `firmware_binaries/readme.md` | 同上，另有商业用途禁止 | `firmware_binaries/readme.md:1-3` |
| 核心源码头 | “GNU General Public License … either version 2 of the License, or (at your option) any later version” | 例 `firmware/source/functions/settings.c:5-8`、`firmware/source/hardware/UC1701.c:8-11`、`firmware/source/hardware/HR-C6000.c:6-9` |
| `mbelib.c` | GPL-2.0-or-later | `firmware/source/dmr_codec/mbelib.c:5-8` |
| 热点 DMR 协议代码（BPTC/Hamming/RS129 等） | GPL-2.0-or-later，来自 MMDVM/MMDVM_HS | 例 `firmware/source/hotspot/BPTC19696.c:2-10` |
| FreeRTOS（amazon-freertos） | MIT | `firmware/amazon-freertos/license/LICENSE` |
| CMSIS | Apache-2.0 | `firmware/CMSIS/core_cm4.h:6-20` |
| NXP SDK（fsl_*） | BSD-3-Clause | `firmware/drivers/fsl_gpio.h:1-7` |
| SEGGER RTT | 类 BSD 的 SEGGER 许可（保留版权声明等） | `firmware/source/SeggerRTT/License.txt` |
| `bin2sgl` 等工具 | 3 条款 BSD 风格许可（部分文件为 GPLv2+ 修改版） | `tools/bin2sgl/bin2sgl/Program.cs:1-30`、`tools/bin2sgl/disclaimer.txt` |
| codec 二进制段 | **非自由/来源不明**：从 Radioddity 官方固件提取；仓库不包含，生成器从已失效地址获取 | `README.md:9`、`BUILD.md:31-35`、`firmware/linkerdata/readme.txt:1-2` |
| 语音提示数据 | 不在源码仓库；由外部 Flash 数据/原厂内容决定，不能假定为 GPL 可再分发 | `firmware/source/functions/voicePrompts.c:38-39`、`:66-81` |

### 7.2 与 AetherDX（GPL-3.0-or-later）的兼容性

1. **GPL-2.0-or-later 与 GPL-3.0-or-later**：GPLv3 项目可以使用 GPLv2-or-later 代码（“or later”允许按 GPLv3 使用）；这是 FSF 的单向兼容。若某文件是 **GPLv2-only**，则**不能**并入 GPLv3 项目。
2. **本仓库的许可状态不干净**：
   - 根 `LICENCE` 和 README 写的是 GPL v2，但源码头多数又写了 “or later”，没有 SPDX 标识；两种声明并存。
   - README 的 “commercial purposes strictly forbidden” 与 GPL 的“不得附加额外限制”相冲突；若视为附加许可条件，则这些文件不是标准 GPL，不能直接当作 GPL 代码使用。
   - 多个第三方组件各自有 MIT/BSD/Apache/SEGGER 等不同许可。
   - codec 二进制段来自原厂固件，明确不属于 GPL 开源代码。
3. **结论（保守、可执行）**：
   - **不要在 AetherDX 中复制 OpenGD77 源码、片段、结构体布局或二进制数据。** 本文档只做研究留痕。
   - 如果将来确实想引用某段代码，必须先做**逐文件**的版权/许可审查（确认是 GPL-2.0-or-later、无附加限制、非第三方受限组件），并保留所有通知；但对本项目而言风险/收益不划算。
   - AMBE codec 二进制、voice prompt AMBE 数据、原厂固件提取物：**一律不复用**。
   - AetherDX 侧继续使用 GPL-3.0-or-later + SPDX；不要引入“仅限业余/禁止商业”的附加条款。
4. **对 AetherDX 主题/APRS 任务的具体含义**：
   - 主题：OpenGD77 没有彩色主题可抄，天然是“重写”。
   - APRS：OpenGD77 没有实现可抄，天然是“重写”。
   - 菜单/语音提示等只能借鉴交互思路，按 OpenRTX 的架构、许可证和代码规范重新实现。

---

<a id="sec8"></a>
## 8. 给 AetherDX 的实施建议

### 8.1 蓝粉白主题：自己做，做在 OpenRTX 的 RGB565 层

**前提核实**：

- OpenRTX 的 MD-UV380 目标是 160×128 RGB565 彩色屏（`platform/targets/MD-UV3x0/hwconfig.h:53-58`），不是 OpenGD77 的单色 UC1701。
- OpenRTX 的 `color_t` 是 8 bit RGBA（`openrtx/include/core/graphics.h:57-64`）。分析时目标工作区已存在自研主题实现：`struct theme_palette` 在 `openrtx/src/ui/default/ui.c:311-344`，颜色变量 `:346-352`，`ui_applyTheme()` `:365-378`；设置枚举 `openrtx/include/core/settings.h:52-59`、字段 `:118`、默认值 `:149`。本节的“建议”应理解为对现有实现的审查/完善方向，而不是要求从零新增。
- OpenGD77 没有彩色主题可参考；它的 `BIT_INVERSE_VIDEO` 是 LCD 黑白反色（第 4 节）。

**配色建议**：

给定颜色：

- 蓝 `#5BCEFA` = `(91, 206, 250)`
- 粉 `#F5A9B8` = `(245, 169, 184)`
- 白 `#FFFFFF` = `(255, 255, 255)`

这两个粉彩色亮度都较高。按 WCAG 相对亮度粗算：

- 白字在 `#5BCEFA` 上对比度约 **1.8:1**，白字在 `#F5A9B8` 上约 **1.9:1**，对大段正文偏低。
- 黑字在 `#5BCEFA` 上约 **11.6:1**，在 `#F5A9B8` 上约 **11.3:1**。

因此建议不要简单地把“白”当成全部文字色，推荐语义映射为：

| 语义角色 | 建议颜色 | 说明 |
|---|---|---|
| 背景 | 白 `#FFFFFF` | 保证正文可读性，也是液晶底色风格 |
| 主强调/标题栏/选中条 | 蓝 `#5BCEFA` | 白字或深色字视形状大小；大面积建议配深色文字 |
| 次强调/图标/边框/状态 | 粉 `#F5A9B8` | 作为块状高亮或装饰，避免小字号白字 |
| 正文文字 | 黑/近黑（可由主题定义） | 在蓝/粉/白底上都保持高对比 |
| 反白选中项 | 蓝/粉底 + 黑字（或深蓝） | 比白字浅底可靠 |

如果用户坚持“蓝/粉作为主背景 + 白字”，建议至少加粗/描边/阴影并接受对比度下降；更稳妥的是用蓝色标题栏、粉色强调块、白色内容区。

**对现有实现的审查/完善建议（不照搬 OpenGD77）**：

1. 当前目标工作区已有 `struct theme_palette`（black/grey/white/accent/title/selected/selected_text）与 `themes[THEME_NUM]`；`THEME_AETHER_BWP` 把蓝映射到 `color_grey`/`selected`、粉映射到 `accent`/`title`，白保留为 `color_white`，选中文字为黑（`openrtx/src/ui/default/ui.c:311-344`）。建议逐项审查这些语义映射是否覆盖所有界面元素，不要简单把所有原本用 `color_grey`/`yellow_fab413` 的地方机械替换。
2. `theme` 字段已追加到 `openrtx/include/core/settings.h:118`（位于 APRS 字段之后），默认 `THEME_CLASSIC`（`:149`）；保持追加式策略，不要再插入或重排字段。设置菜单已接入 `D_THEME`（`openrtx/include/ui/ui_default.h:144`、`openrtx/src/ui/default/ui_menu.c:288`），应检查主屏、菜单、APRS、设置等页面在运行时切换主题后都能正确重绘（当前 `ui.c:883` 等位置调用了 `ui_applyTheme()`）。
3. 不要全仓库机械替换 `color_white`/`color_black`：检查 `openrtx/src/ui/default/` 中所有 `color_grey`/`yellow_fab413`/`color_title`/`color_selected` 使用处；保持 Module17 已有 UI 不变。
4. 复用 OpenRTX 已有的 `gfx_*` 和 RGB565 转换；不要在 UI 中直接写 LCD 控制器寄存器。
5. 颜色对比度/可读性用 **MD-UV380 实机**确认；当前实现中 `selected_text` 为黑、蓝/粉作为选中/标题/强调色，方向正确；仍需检查白字是否落在浅蓝/浅粉填充上（对比度约 1.8:1），必要时改黑字、描边或调整色块用途。
6. 不要引入 OpenGD77 的 `BIT_INVERSE_VIDEO` 语义作为主题；如果以后在单色平台用，应把它当“显示反色”，不要和 RGB 主题混在一个枚举里，除非明确抽象为“显示能力”。

### 8.2 APRS 接收解码：OpenGD77 没有现成实现，按 OpenRTX 自己的协议层做

现有 AetherDX APRS 的分层（按 5.2 的快照）：

- 音频调制：`aprs::Afsk1200`（TX）。
- 帧格式：`aprs::Ax25Frame`（FCS + UI 帧编码）。
- 信标语义：`aprs::AprsBeacon`（状态/位置）。
- 运行集成：`OpMode_FM.cpp`（发射状态机）+ `toneGen_afskStart()`。
- 设置/UI：`settings.aprs*` 字段、APRS 菜单、`MENU_APRS_RX`。
- 接收存储：`aprs_rx_store`（当前只有存储）。

**建议新增/补齐的模块**（命名示意）：

1. **AFSK1200 解调器**：从 FM 接收音频采样中检测 Bell 202 两个频率、做符号定时/判决；不要修改现有 `Afsk1200` 的 TX 语义（或拆成 `Afsk1200Tx` / `Afsk1200Rx`）。考虑使用 OpenRTX 已有 `core/fir.hpp`/`iir.hpp` 和 M17 的定时/相关器经验（不复制 OpenGD77）。
2. **HDLC 解帧**：检测 0x7E flag、连续 1 的位去填充、成帧、FCS 校验。可以复用现有 `ax25Fcs()` 计算/校验，但需补“接收帧缓冲 + 长度上限 + 8 位对齐”逻辑；注意 `Ax25Frame::MAX_BITS` 给出的是 TX 最坏位数，RX 缓冲同样要留边界。
3. **AX.25 帧解码**：解析目的/源/中继地址、控制字段（UI=0x03）、PID（0xF0）和信息字段；校验地址长度（7 字节/地址）、SSID 和 H 位。
4. **APRS 信息解析**：至少支持位置（`!`/`/`/`@` 等）与状态（`>`）；提取 `hasPosition`、`latitude`、`longitude`、`info`；把“源呼号- SSID”和原始信息填入 `struct aprsRxRecord`。
5. **接入接收路径**：在 FM RX 音频链路中采样（不要在 UI/主循环里阻塞解码）；解码结果用无锁/临界区安全方式写入 `aprsRxStore`；只在 `state.settings.aprsRxEnabled` 时运行；RX 完成与发射状态机互斥，避免与 beacon TX 冲突。
6. **UI 与状态**：复用现有 `MENU_APRS_RX` 列表和 `aprsRxStoreGet()`；补齐“无数据/新包/解析失败”的提示；建议在 APRS 设置页显示接收开关与最近包计数。
7. **测试**：为 AFSK 解调、HDLC 解帧、AX.25/APRS 解析写单元测试/离线样本测试（使用仓库的 Catch2 结构）；至少覆盖：纯噪声、bit stuffing、FCS 错误、最短/最长帧、位置和状态格式、SSID=15。测试资源按项目规则用 `meson.project_source_root()` 定位。
8. **设置与持久化**：`aprsRxEnabled` 已经在 settings 末尾；若还要加 RX 相关字段，继续追加并配合 state 校验（`openrtx/src/core/state.c` 当前已有范围校验逻辑）。不要照搬 OpenGD77 的 `settingsSaveIfNeeded`/EEPROM 整结构写入策略。

**不要做的事**：

- 不要从 OpenGD77 找 APRS 代码——没有。
- 不要把 OpenGD77 的 DMR/MMDVM 热点协议误当 APRS；DMR 色码/语音都是另一个协议族。
- 不要在 UI 里直接调用射频/音频驱动；遵循 OpenRTX 的 rtx/OpMode 边界。
- 不要复制 OpenGD77 的 `Ax25Frame` 或任何其他代码。

### 8.3 其他低风险借鉴（可选）

在完成主题与 APRS 接收之后，如果还需要，再从 OpenGD77 学习以下**交互模式**（仍在 OpenRTX 里重写）：

- 设置页进入时保存快照、RED 取消恢复（`firmware/source/user_interface/menuDisplayOptions.c:62-65`、`:329-381`）。
- 设置值的边界/合法性校验先在输入边界做一次（类似 `firmware/source/functions/settings.c:108-135` 的带宽校验思路）。
- 语音提示“短语拼装队列 + 播放状态机”的组织方式（OpenRTX 已有 `vp_announce*`，不要另起炉灶）。
- 菜单页的三行滚动 + 每项 enum 的分离：有助于给 APRS 设置页、主题页保持结构。

### 8.4 建议执行顺序

1. **主题**：先完成 UI 语义颜色抽象 + 蓝粉白主题设置 + MD-UV380 实机对比度确认（改动局部，风险可控）。
2. **APRS 接收**：先解调/解帧的离线测试，再接 FM RX 与 `aprsRxStore`/UI；不要在未完成协议测试前把它接到主循环。
3. **低风险菜单/设置一致性改进**：如设置修改的取消恢复、输入合法性校验。
4. **暂不碰 DMR/AMBE/hotspot**：与当前 APRS/主题目标无关，且法律与硬件依赖最重。

---

<a id="appendix-a"></a>
## 附录 A：关键文件索引

> 行号均指参考仓库 `b843c1f` 当前文件。

| 文件 | 看点 |
|---|---|
| `firmware/Makefile:9-32` | 电台目标与 SGL 输出名 |
| `firmware/Makefile:37-64` | 源文件、`OZERO_SOURCES` |
| `firmware/Makefile:81-108` | NXP SDK/USB 源、头文件路径 |
| `firmware/Makefile:175-190` | 源集合、newlib/redlib 选择 |
| `firmware/Makefile:208-238` | 编译/链接选项、后处理生成 SGL |
| `firmware/Makefile:240-253` | `-O0` 特殊编译规则、汇编/C 规则（无 `.cpp`） |
| `firmware/linkerscripts/firmware_memory.ld:5-19` | Flash/RAM 区域 |
| `firmware/linkerscripts/firmware_newlib.ld:41-46`、`:107-112` | codec 二进制段的固定地址 |
| `firmware/source/dmr_codec/codec_bin.S:18-22` | 两个外部 codec 段的 `.incbin` |
| `firmware/include/dmr_codec/codec.h:30-32` | AMBE 解码/编码固定入口地址 |
| `firmware/source/firmware.c:33-40` | 启动入口、VTOR、时钟、创建主任务 |
| `firmware/source/main.c:54-65` | `mainTask` 创建与调度器启动 |
| `firmware/source/main.c:249-410` | 初始化链 |
| `firmware/source/main.c:420-1124` | 主循环/事件分发/关机 |
| `firmware/source/main.c:282-283` | 用 `BIT_INVERSE_VIDEO` 初始化显示 |
| `firmware/source/hardware/HR-C6000.c:1359-1389` | HR-C6000 任务 |
| `firmware/source/hardware/HR-C6000.c:1307-1314` | DMR RX 初始化寄存器 |
| `firmware/source/hardware/HR-C6000.c:1432` | `tick_HR_C6000` |
| `firmware/source/functions/trx.c:593-705` | 频率/模式设置 |
| `firmware/source/functions/trx.c:762-807` | RX 激活 |
| `firmware/source/functions/trx.c:809+` | TX 激活 |
| `firmware/include/functions/settings.h:47-106` | 位选项与 `settingsStruct_t` |
| `firmware/include/functions/settings.h:201-240` | C11 `_Generic` 设置宏 |
| `firmware/source/functions/settings.c:57-93` | 保存/加载与魔数校验 |
| `firmware/source/functions/settings.c:178-306` | 默认设置 |
| `firmware/source/functions/settings.c:480-493` | 非 RD5R 上 `settingsSaveIfNeeded` 为空 |
| `firmware/include/hardware/UC1701.h:60-69` | 128×64/128×48 单色屏尺寸 |
| `firmware/include/hardware/UC1701.h:82-112` | `bool color` 绘图 API、反色 API |
| `firmware/source/hardware/UC1701.c:46`、`:55-74` | 1024 B 1bpp 帧缓冲、像素置位 |
| `firmware/source/hardware/UC1701_transfer.c:127-180` | `ucSetInverseVideo`/`ucBegin`，`0xA7`/`0xA4` |
| `firmware/source/io/display.c:28-96` | 显示初始化、背光、亮度 |
| `firmware/source/user_interface/menuDisplayOptions.c:48-51`、`:162-165`、`:653-662` | 显示菜单枚举、Colour 项、切换反色 |
| `firmware/include/user_interface/languages/english.h:120-121`、`:165` | “Invert/Normal/Colour” 文案 |
| `docs/OpenGD77_User_Guide_CN.md:930-934` | 官方文档对 “颜色模式” 的解释（黑白反色） |
| `firmware/source/user_interface/menuSystem.c:25-122`、`:174-294` | 菜单栈、功能表、事件 tick |
| `firmware/source/user_interface/menuSystem.c:351-371` | 主菜单条目 |
| `firmware/include/functions/voicePrompts.h:21-91` | 提示枚举/API |
| `firmware/source/functions/voicePrompts.c:38-122`、`:166-277` | Flash TOC、缓存、播放；AMBE 帧 |
| `firmware/include/user_interface/uiLocalisation.h:21-62` | 语言数量、字符串表顺序约束 |
| `firmware/source/functions/codeplug.c:29-76` | Codeplug 地址表 |
| `firmware/source/functions/codeplug.c:431-572` | 缓存/读取/写回 |
| `firmware/include/functions/codeplug.h:38-86`、`:102-246` | 结构体与容量 |
| `firmware/source/usb/usb_com.c:43-130` | CPS/热点模式切换、CPS 读命令、访问区 |
| `firmware/source/user_interface/uiCPS.c:38-96` | CPS UI 与屏幕命令 |
| `tools/bin2sgl/bin2sgl/Program.cs:1-30` | `.sgl` 的头部/加密说明 |
| `tools/bin2sgl/bin2sgl/bin2sgl.c` | `bin2sgl` 的 C 实现 |
| `tools/font_tools/` | UC1701 字体工具，仅单色屏使用 |

---

<a id="appendix-b"></a>
## 附录 B：检索与核对记录

以下是写作时执行的静态检查（未编译）：

| 检查项 | 结果 |
|---|---|
| `git log -1` | `b843c1f050ebcfdb7aea7fad9182af13bc5ef3e6`，`main`，2022-05-19 |
| `firmware/` 中 `.cpp/.cc/.cxx` | 无 |
| 全仓库（排除 `.git`）`.cpp` | 无 |
| `firmware/` 中 `APRS/aprs/AX.25/AFSK/afsk` | 无匹配 |
| 全仓库中 `APRS` | 仅用户指南中对 Brandmeister APRS 栏目的说明（`docs/OpenGD77_User_Guide_CN.md:471`、`docs/OpenGD77_User_Guide.md:579`） |
| `firmware/` 中 `theme/palette/displayColour/colourTheme` | 无匹配 |
| `firmware/` 中 `colour/color` | DMR 色码、单色反色/高亮、语言标签；无 RGB 主题 |
| `firmware/linkerdata/` | 只有 `codec_dat_files_creator.exe`、`disclaimer.txt`、`readme.txt`；无 codec `.bin` |
| `firmware/source/hardware/EPL003.c` | 不存在（但 Makefile 引用） |
| `firmware_binaries/` | 只有 `firmware.txt`、`LICENCE`、`readme.md`；无 `.sgl`/`.bin` |
| 仓库根 `LICENCE` | GNU GPL Version 2 |
| 源码多数文件头 | GPL v2 or later（例 `firmware/source/functions/settings.c:5-8`） |
| README/readme 附加文字 | “仅限业余/教育、禁止商业用途” |
| 目标 UV380 屏幕配置（当前工作区） | 160×128，`CONFIG_PIX_FMT_RGB565`（`platform/targets/MD-UV3x0/hwconfig.h:53-58`） |
| 目标工作区 APRS 状态（分析快照） | 分析期间工作区有 APRS/主题相关工作（后续可能已提交或继续修改）；APRS 有 TX 协议/设置/UI/存储，RX 解码链按协议文件推断仍需实现（以当前文件为准） |

> 备注：目标工作区由用户及其他工作继续修改时，目标侧行号可能变化；本报告对 OpenGD77 的引用固定于 commit `b843c1f`，对 AetherDX 的描述以本文写作时的快照为准。
