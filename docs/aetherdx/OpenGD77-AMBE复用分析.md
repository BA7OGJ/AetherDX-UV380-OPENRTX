<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenGD77 MD-UV380 AMBE 语音复用分析

> 只读分析文档，面向 AetherDX / OpenRTX（TYT MD-UV380：STM32F405 + HR-C6000 + AT1846S）。
>
> 参考树（下称“参考树”）：`D:\tyt uv380\opengd77-ref\OpenGD77-MDUV380-20260131\OpenGD77_MDUV380_DM1701_20260130`。源码根为其中的 `MDUV380_firmware/`，工具在 `MDUV380_firmware/tools/`。文中以 `application/...`、`Core/...`、`tools/...` 开头的路径均相对于 `MDUV380_firmware/`；`README.md`、`license.txt`、`prepare`、`prepare.bat` 位于包根。
>
> 目标树：`D:\tyt uv380\openrtx\OpenRTX`，分析日期 2026-12-15。
>
> 分析方式：静态阅读源码、链接脚本与工具脚本；只在临时目录运行了 `codec_cleaner -C` 以确认占位文件的尺寸/内容。分析阶段**未自行编译固件、未刷机、未修改参考树、未修改目标源码、未 commit/push**；本文只新增文档。并行的 DMR 驱动已另行编译通过。
>
> **工作区状态说明（2026-12-15）：** 分析期间，目标工作区加入了并行任务的 DMR 驱动改动（`platform/drivers/baseband/HR_C6000.{h,cpp}`、`HR_C6000_UV3x0.cpp`、`radio_UV3x0.cpp`、`platform/targets/MD-UV3x0/{hwconfig.c,hwconfig.h,pinmap.h,platform.c}`）。其中已经包含 HR-C6000 **V_SPI/SPI2**、DMR LC/AMBE 读写 API 与 `dmrMode()` 更新；这些改动已通过 UV380 固件编译，但尚未上机验证。本文第 2.3 节和现状描述按该状态记录。I2S3 驱动仍不存在。
>
> **许可证与来源记录**：参考树根目录 `license.txt` 与各源文件头为 **BSD-3-Clause + 第 4 条禁止商业使用**（`LICENSE` 文本同此），不是标准 GPL 兼容许可。用户报告（2026-12-15）已就“仅自用电台并重新发布开源”询问 OpenGD77 维护者并获同意；本文按该报告记录，建议把维护者的书面答复单独归档到项目文档。该确认只覆盖 OpenGD77 项目有权许可的代码，**不覆盖原厂固件、从原厂固件提取的 AMBE donor 二进制，以及任何第三方（如 DVSI）AMBE 实现或数据**。复用 OpenGD77 源码时必须保留原版权与许可声明，并登记到 REUSE 元数据；AetherDX 为 GPL-3.0-or-later，两者的兼容性仍应在项目层面留档确认。**本仓库、发布包、CI 产物和预编译固件都不得包含 AMBE donor 二进制。**

相关文档：[OpenGD77-DMR解析与抽取方案.md](OpenGD77-DMR解析与抽取方案.md)、[OpenGD77-代码解析.md](OpenGD77-代码解析.md)。

---

## 0. 结论速览

| # | 结论 | 关键依据 |
|---|---|---|
| 1 | OpenGD77 的 MD-UV380 代码**不包含 AMBE 算法**，只有对原厂固件中 AMBE 二进制的包装：固定地址、内联汇编、固定 ABI。官方固件的 AMBE 片段由用户本地提供，刷机/打包时合并进 OpenGD77 镜像。 | `README.md:10-11`；`application/include/dmr_codec/codec.h:37-58`；`application/source/dmr_codec/codec_interface.c:35-172`；`tools/opengd77_stm32_firmware_loader.py:717-853` |
| 2 | 链接期用 **297,904 字节（0x48BB0）** 的空白 `.codec_bin_section_1` 占位，固定放在 **0x0807537C**（镜像内偏移 0x6937C）。占位内容为 0xFF 时 `codecIsAvailable()` 返回 false，运行时把 DMR 置为不可用，FM 仍可工作。 | `STM32F405VGTX_FLASH.ld:156-160`；`application/include/dmr_codec/codec.h:38`；`application/source/dmr_codec/codec.c:1249-1254`；`application/source/applicationMain.c:433`；`application/source/linkerdata/readme.txt:1-3` |
| 3 | AetherDX 现有 UV380 flash 区域 **[0x0800C000, 0x080E0000)** 已经覆盖 0x0807537C：代码区在固定锁存段之前有约 189 KB 余量，锁存段之后到设置区之前还有 0x220D4（139,476）字节。**从链接/flash 几何上，固定 donor 段是可行的。** | `platform/mcu/STM32F4xx/linker_script_MDx.ld:59-69`；`platform/drivers/NVM/nvmem_settings_MDx.c:64`；本次构建 `openrtx_mduv3x0_bin` = 0x3AF10 |
| 4 | 合并必须在 `radio_tool --wrap` **之前**对原始 `_bin` 做；AetherDX 的 `_wrap` 比 `_bin` 大 0x200 字节（本次构建实测），flash 脚本检查的是 wrap 容器头。把 donor 直接塞进 `_wrap` 会错位。 | `meson.build:1119-1122,1174-1181`；`scripts/flash_uv380.sh:133-137,191`；本次构建 `_bin`=241,424、`_wrap`=241,936 |
| 5 | OpenGD77 的 codec PCM 走 **I2S3 全双工、8 kHz、16-bit**（PA15=WS、PC10=CK、PC11=I2S3_ext_SD、PC12=I2S3_SD）。AMBE 语音帧走 **V_SPI（硬件 SPI2，PB12 CS、PB13/14/15）页 0x03**；LC 仍走 **U_SPI（PE2–PE5 bit-bang）页 0x02**。目标工作区已并行加入 V_SPI/SPI2 与 `readDmrLc/writeDmrLc`、`readDmrAmbe/writeDmrAmbe`（已编译，未上机），但仍无 I2S3 驱动；AetherDX 已有 **ADC 输入 + HR-C6000 内部 DAC 输出** 的 8 kHz 音频流，理论上可复用，是否能满足 DMR 时序需实机验证。 | `Core/Src/main.c:463-471`；`Core/Src/stm32f4xx_hal_msp.c:358-361,386,404`；`Core/Inc/main.h:167-174`；`application/source/interfaces/spi.c:211-340`；`application/source/functions/sound.c:355-359,409,442`；AetherDX `platform/targets/MD-UV3x0/hwconfig.c:84`、`platform.c:64-72`、`pinmap.h:109-112`、`platform/drivers/baseband/HR_C6000.cpp:91-114`；`platform/drivers/audio/audio_MDx.cpp:99,109-110`、`platform/drivers/audio/Cx000_dac.cpp:91-105,172-206` |
| 6 | 主要阻塞不是链接，而是：**许可证/来源**、**固定 ABI/地址与固件版本绑定**、**缺 DMR 模式与音频/时隙状态机**、以及 **10,476 字节 RAM 的 codec 配置缓冲** 和 8 kHz/60 ms 节拍。没有 donor 时只能做无语音 DMR（LC/呼叫显示/静音），FM 不受影响。 | 第 3、4、5 节 |
| 7 | 不建议发布任何包含 donor 的二进制；如果不用原厂固件，只能走合法 AMBE 实现/授权 SDK、外部硬件声码器，或热点/主机侧语音等替代路线。 | 第 4 节 |

---

## 1. OpenGD77 MD-UV380 的 AMBE 机制

### 1.1 文件与职责

| 文件 | 作用 / 关键内容 |
|---|---|
| `application/include/dmr_codec/codec.h` | 固定地址与导出 API。MD-UV380 分支：`CODEC_LOCATION_1 = 0x807537C`（第 38 行），长度 `0x7ec`/`0x2000`/`0x100`（第 43-45 行），`AMBE_DECODE = 0x08075954`、`AMBE_ENCODE = 0x080754ac`、`AMBE_ENCODE_ECC = 0x08075864`（第 51-53 行）。 |
| `application/source/dmr_codec/codec_bin.S` | 只做 `.section .codec_bin_section_1` 与 `.incbin "../application/source/linkerdata/codec_bin_section_1.bin"`（第 28-29 行）；该 `.bin` 不在源码包中。 |
| `application/source/dmr_codec/codec.c` | 运行时配置表、`initFrame()` 的 G.2312/Golay 位处理、`codecInit()`、`codecIsAvailable()`、`codecEncode()` 循环。真正声码器函数不在其中。 |
| `application/source/dmr_codec/codec_interface.c` | 用内联汇编 `BL` 到上面三个绝对地址；负责 9 字节 AMBE 块与 PCM 声明的衔接。 |
| `STM32F405VGTX_FLASH.ld` | 把 `.codec_bin_section_1` 固定在 `0x807537C`，应用 flash 起点仍为 `0x800C000`（第 70、156-160 行）。 |
| `tools/opengd77_stm32_firmware_loader.py` | STM32 固件加载器；从用户选择的“官方 donor 固件”读取固定偏移片段并合并到 OpenGD77 镜像。 |
| `tools/codec_cleaner.exe` / `.Linux` | 分析/清理 codec 区域；`-C` 生成链接所需的空白 `codec_bin_section_1.bin`。`prepare.bat` 与 `prepare` 脚本调用它。 |
| `README.md:10-11` | 明确说明源码不含 DMR 所需 AMBE codec，由官方固件经 OpenGD77CPS 或 firmware loader 合并提供。 |

### 1.2 链接占位、固定地址与运行时门控

- 参考树在正常构建前调用 `codec_cleaner -C`（`prepare.bat:3-6`、`prepare:3-6`、`linkerdata/readme.txt:1-3`）。本次在临时目录执行该工具，生成的 `codec_bin_section_1.bin` 为 **297,904 字节 = 0x48BB0**，内容全为 `0xFF`。这个占位文件被 `codec_bin.S` 引入，链接器再把它固定在 **0x0807537C**（`codec.h` 原文写作 `0x807537C`；`STM32F405VGTX_FLASH.ld:156-160`）。
- `codecIsAvailable()` 读取 `0x0807537C` 首个 32 位字，只有等于 **0x4FF0E92D** 才认为可用（`codec.c:1249-1254`）。空白 0xFF 不会通过；`applicationMain.c:433` 把结果存入 `uiDataGlobal.dmrDisabled`，从而在占位未合并 donor 时关闭 DMR 功能，FM 模式照常运行。
- 对 STM32F405，镜像从 `0x0800C000` 起算，因此固定地址 `0x0807537C` 正好是镜像内偏移 **0x6937C**。`CODEC_LOCATION_1`、`AMBE_DECODE`、`AMBE_ENCODE`、`AMBE_ENCODE_ECC` 对应的段内偏移分别为：
  - 段首 `0x0807537C`（`CODEC_LOCATION_1`）
  - `AMBE_ENCODE`：`0x080754AC`，段内 `+0x130`
  - `AMBE_ENCODE_ECC`：`0x08075864`，段内 `+0x4E8`
  - `AMBE_DECODE`：`0x08075954`，段内 `+0x5D8`

  这四项都由 `codec.h:38,51-53` 硬编码，**没有符号表、没有版本字段、没有运行时重定位**。

### 1.3 声码器包装的 ABI 与 PCM 数据流

`codecDecode()`（`codec_interface.c:35-93`）对每个 9 字节 AMBE 块：

1. `initFrame(indata_ptr, bitbuffer_decode)` 把 9 字节解成 49 位中间格式（`codec.c:1097-1159`）；
2. `soundSetupBuffer()` 取得当前 PCM 写缓冲；
3. 以 `r0=当前PCM缓冲`、`r1=80`、`r2=bitbuffer_decode`、`r3=0`，并把 `0/0|1/ambebuffer_decode` 压栈后 `BL AMBE_DECODE`（第 54-67、76-89 行）；
4. 每个 9 字节块调用 **两次** `AMBE_DECODE`，两次后各 `soundStoreBuffer()` 提交一个 160 字节 PCM 缓冲。

`codecEncodeBlock()`（`codec_interface.c:95-172`）对每个 9 字节块：

1. 两次 `soundRetrieveBuffer()`，各 `BL AMBE_ENCODE`（第 111-149 行），参数包含 `0x1840/0x2000` 和 `0x800` 等常量以及 80；
2. `BL AMBE_ENCODE_ECC`（第 154-163 行）生成纠错数据；
3. 最后把 `uint16_t bitbuffer_encode[72]` 按位打回 9 字节（第 165-171 行）。

调用约定完全依赖寄存器/栈布局和内联汇编，不能通过 C 原型的正常链接替换成其他实现。若想复用这个包装，替代的 AMBE 库也不能只提供“普通 C 函数”，必须匹配这套 ABI。

一个 DMR 帧是 27 字节 = 3×9 字节（`HR-C6000.c:66` `NUM_AMBE_BLOCK_PER_DMR_FRAME`）。解码时每 9 字节块两次调用，所以 27 字节得到 **6 个 PCM 缓冲**；编码时每 9 字节块消耗两个 PCM 缓冲，同样 60 ms 一个 27 字节帧。源码注释 `sound.c:468-473` 明确写“The AMBE codec decodes 1 DMR frame into 6 buffers”。

PCM 缓冲与节拍（`sound.h:71-73`、`i2s.h:36-44`、`sound.c:355-359,468-476`）：

| 项目 | 值 | 说明 |
|---|---:|---|
| `WAV_BUFFER_SIZE` | 160 字节 | 80 个 int16 样本，8 kHz 下 10 ms |
| `WAV_BUFFER_COUNT` | 30 | 4,800 字节；可容纳 5 个 DMR 帧（每帧 6 个缓冲） |
| `WAV_BUFFER_AMBE_PREBUFFERING_COUNT` | 12 | 2 个 DMR 帧、120 ms 预缓冲 |
| 每帧解码输出 | 6×160 = 960 字节 | 60 ms、8 kHz、16-bit 单声道 |
| `AMBE_DECODE`/`ENCODE` 的“80” | 80 个样本 | 对应一次调用 10 ms 的 PCM |

这些数字是 AetherDX 接入时缓冲/延迟设计的直接输入。

### 1.4 原厂 AMBE donor 的提取与合并（firmware loader）

参考树的 `tools/opengd77_stm32_firmware_loader.py`（版本 1.1.1）是 OpenGD77CPS/加载器这一机制的代码证据。流程如下（行号均指该脚本）：

1. 用户在 `~/.gd77firmwareloader.ini` 的 `[GLOBAL] SourceSTM32Firmware` 中指定自己持有的官方固件（第 829-836、940-948、963、999-1015 行）。默认没有 donor 时打印“FM Only firmware”（第 855-856 行）。
2. 加载器先检查待刷镜像头部，不允许直接刷官方 donor 固件本身（`OutSecurityBin`，第 719-727、819-827 行）。
3. 有 donor 时，打开官方固件文件，**seek 到 0xC2C7C，读取 0x48BB0 字节**（第 835-840 行）。
4. 对该片段按 `MD9600_ENCODE_CIPHER[(j + (0x6937C % 1024)) % 1024]` 做 XOR（第 845-848 行）。
5. 把片段写入 OpenGD77 打开镜像的 **0x6937C 偏移**（第 850-853 行）。因为应用起始地址为 `0x0800C000`，落点就是 `0x0807537C`；脚本还要求镜像长度至少覆盖 `0x48BB0 + 0x6937C`（第 851 行），否则不合并。
6. 之后对整个待刷镜像按平台再做一次 XOR（MD-UV380 用 `MDUV380_ENCODE_CIPHER`，第 858-867 行），并只从 `0x0800C000` 开始写 flash（第 724-735、883-930 行）。

注意：这是一个**版本/布局高度绑定**的实现。即使平台是 MD-UV380，donor 片段也固定从官方文件偏移 `0xC2C7C` 读取并用 `MD9600_ENCODE_CIPHER` 处理，而整镜像刷写用 `MDUV380_ENCODE_CIPHER`。这说明加载器隐含假设“官方固件文件 + 该代 AMBE 段布局”始终一致；换官方固件版本或换机器批次就可能失效。OpenGD77CPS 可能有另一套实现，但不在本参考树中；复用时必须以实际官方固件和 `0x4FF0E92D` 签名验证为准，不能把偏移当成通用协议。

`codec_cleaner` 的 `-i/-o` 还可清除输入镜像的 codec 区域（工具用法字符串），但这不是把 donor 合法化的手段；它只处理本地文件。

### 1.5 `codec.c` 里的表与位处理属于“声码器相邻代码”

除了包装逻辑，`codec.c` 还包含：

- `ambebuffer_decode_init`（第 33 行，0x7EC 字节）、`ambebuffer_encode_ecc_init`（第 677 行，0x100 字节）、`ambebuffer_encode_init_RLE32`（第 695 行，运行时展开到 0x2000 字节）；
- `CREATOR_DATA_ARRAY`（第 736 行）、`MASTER_MATRIX`（第 738 行，2048 项）；
- `g2312()`（第 1065 行）与 `initFrame()`（第 1097 行）的 49 位映射/纠错处理；
- `codecInitInternalBuffers()`（第 1227-1235 行）对 0x7EC + 0x2000 + 0x100 字节状态/配置的初始化。

这些内容显然是为 AMBE 声码器服务的，不是通用 DMR 成帧代码。它们是否属于 OpenGD77 有权许可的原创代码、是否源自原厂固件或 DVSI/第三方参考实现，现有树内信息不足以判定。**在来源确认之前，不要像普通 OpenGD77 源码那样整份复制 `codec.c`；尤其不要把上述数据表和 `g2312`/`initFrame` 当作“纯 DMR 协议代码”带进 AetherDX。** 最保守的做法是把整个 AMBE wrapper 视作 donor 相关，只参考其接口和时序，使用独立实现或授权库。

---

## 2. AetherDX 的链接、flash 与音频现状

### 2.1 flash 与镜像几何

AetherDX 的 MD-UV380 使用共享的 `platform/mcu/STM32F4xx/linker_script_MDx.ld`（`meson.build:839-846` 的 `mduv3x0_opts` 指定了它）：

| 区域 | 地址 | 长度 | 说明 |
|---|---|---|---|
| Bootloader | `0x08000000`–`0x0800BFFF` | 48 KiB | 应用不可覆盖；镜像起点 `0x0800C000`（`meson.build:963-968`） |
| 应用 flash（链接器 `flash`） | `0x0800C000`–`0x080DFFFF` | 0xD4000 = 848 KiB | `linker_script_MDx.ld:59-69`，`LENGTH = 1M - 48K - 128K` |
| 设置区（sector 11） | `0x080E0000`–`0x080FFFFF` | 128 KiB | `nvm_settings_MDx.c:64` `baseAddress = 0x080E0000`；链接器明确预留，应用不得越界 |
| 待复用 donor 段 | `0x0807537C`–`0x080BDF2B` | 0x48BB0 | 起点在应用 flash 内，镜像内偏移 0x6937C |

当前构建产物（2026-12-15 的 `build_cm4`，为**并行 DMR 改动之前**的构建，仅用于量级参考；改动合入后需重新确认镜像大小）：

| 文件 | 大小 | 备注 |
|---|---:|---|
| `openrtx_mduv3x0_bin` | 241,424 字节 = 0x3AF10 | objcopy 生成的原始镜像，从 0x0800C000 起 |
| `openrtx_mduv3x0_wrap` | 241,936 字节 | 比 `_bin` 大 0x200 字节；`radio_tool --wrap -r UV3X0 -s 0x0800C000:...` 产物（`meson.build:1174-1181`） |

`scripts/flash_uv380.sh` 刷的是 `_wrap`（第 20、117-118、191 行），并在偏移 0x30 检查 TYT 型号魔数 `02 17 0c`（第 133-137 行）。因此 **wrap 是带容器的镜像，不是从 0x0800C000 开始的裸 bin**。合并 donor 时，必须对 `openrtx_mduv3x0_bin` 操作（偏移 0x6937C 对应 flash 0x0807537C），或者明确给 `_wrap` 补 0x200 偏移；不能直接照搬 OpenGD77 加载器的偏移到 `_wrap`。

AetherDX 当前 `_bin` 只有 0x3AF10，**小于 donor 段的起点偏移 0x6937C**。所以仅“留着不写”不够：链接阶段必须生成并保留一个至少延伸到 0xB1F2C（0x6937C+0x48BB0）的镜像，典型做法是像 OpenGD77 一样放一个固定地址的 0x48BB0 字节占位段。若不加占位段，后续 post-build 合并时输出文件长度不足，加载器/脚本无法写入完整 donor。

几何可行性核算：

- 固定段起点偏移：0x6937C（430,972 字节）；段长：0x48BB0（297,904 字节）；段终点镜像偏移：0xB1F2C，对应 `0x080BDF2C`。
- 应用 flash 剩余到设置区：`0x080E0000 - 0x080BDF2C = 0x220D4`（139,476 字节）。
- 固定段之前可用空间：0x6937C（430,972 字节）。当前镜像 0x3AF10，尚有 0x2E46C（189,548）字节余量。
- 也就是说：**只要 `.text`+`.rodata` 等放在固定段之前的代码不超过 430,972 字节，且固定段之后到 0x080E0000 的内容不超过 139,476 字节，UV380 可以容纳该 donor 段。** 共享 `linker_script_MDx.ld` 的 MD-380、MD-9600 等目标不要无条件加这个段；应只给 UV380 使用专用链接脚本/条件，并用 `ASSERT` 防止越界。

### 2.2 固定段与 post-build 合并的可行性

**结论：仅从链接和 flash 角度，可行；但有三个前提。**

1. **固定段必须由链接脚本显式占位。** 需要把 `.codec_bin_section_1`（或 AetherDX 自己的段名）放在 `ABSOLUTE(0x0807537C)`，用 `KEEP`/填充保持 0x48BB0 字节，并保证其前面的代码不压到该地址。可参考 OpenGD77 `STM32F405VGTX_FLASH.ld:156-160` 的写法，但不要复制它的整个 flash 布局（参考树用 0x800C000+976K，AetherDX 要到 0x080E0000 为止给 128K 设置区）。
2. **占位内容本身不能来自原厂固件。** 构建时应生成 0xFF 或 0x00 空白占位（可在构建时由脚本生成，不提交 donor），使 `codecIsAvailable()` 失败（若采用该门控），从而没有 donor 的公开构建保持 FM/无语音状态。若只在需要 DMR 的本地构建中启用这个 section，也要确保不把 donor 写进源码树。
3. **post-build 合并脚本必须在本机、显式指定 donor 时运行。** 输入是原始 `_bin` 和用户自己持有的官方固件；脚本按已验证的偏移/长度提取、校验签名/哈希、写入 `_bin` 偏移 0x6937C，再生成一个只存在于本地的 `*_donor_bin` 供 wrap。脚本本身可以入库（不包含 donor），但不能在 CI 或发布流程中自动运行，也不能把合并后的任何镜像提交/发布。

关键**未验证风险**：现有证据只能证明参考树把 0x48BB0 字节搬到该地址并在 OpenGD77 的布局下运行。该片段内部是否有对其他 flash/RAM 绝对地址的引用、是否依赖 OpenGD77 的 RAM 布局或中断时序，未做反汇编验证。AetherDX 的 `.text`/RAM 布局与 OpenGD77 不同；即使 flash 地址一致，若片段引用了自身之外的绝对地址，直接搬运会崩溃。**在把它当作可复用方案前，需要反汇编检查该 0x48BB0 片的绝对引用（或做最小上电验证）**；加载器/包装层没有提供重定位信息。

另外，OpenGD77 加载器用 `codecIsAvailable()` 只校验首字 0x4FF0E92D，无法区分版本/ABI。AetherDX 若实现合并，应额外做长度/哈希/固定入口校验（例如发布时登记的官方固件版本对应的 SHA-256 或至少校验段内关键入口/首字），并在不匹配时拒绝合并或关闭 DMR 语音，而不是只信 4 个字节。

### 2.3 PCM 路径与引脚/总线（含 V_SPI/SPI2）

#### OpenGD77 MD-UV380 的做法

- **U_SPI（C6000 配置与 LC）**：参考树 SPI0 是 PE2–PE5 的 bit-bang（`Core/Inc/main.h:111-118`、`application/source/interfaces/spi.c:211-273`）；LC 页 0x02 用 `SPI0ReadPageRegByteArray(0x02,...)` / `SPI0WritePageRegByteArray(0x02,...)`（`HR-C6000.c:672,1772,1896,2174`）。AetherDX 的 `c6000_spi`（PE2–PE5，`hwconfig.c:30,75`）就是这一路；工作区并行改动已在 `HR_C6000.cpp:91-101` 加入 `readDmrLc/writeDmrLc`。
- **V_SPI（C6000 语音/AMBE 数据）**：参考树 SPI1 是**硬件 SPI2**：`Core/Inc/main.h:167-174` 定义 CS=PB12、SCK=PB13、MISO=PB14、MOSI=PB15；`application/source/interfaces/spi.c:275-340` 用 `hspi2` 访问，`HR-C6000.c:1161,1777,1799` 只通过该接口读写页 0x03 的 27 字节 AMBE 帧。AetherDX 工作区已并行加入：`c6000_vspi`（`platform/targets/MD-UV3x0/hwconfig.c:84`）、SPI2 初始化（`platform.c:64-72`，5.25 MHz = APB1 42 MHz / 8，CPOL high）、`pinmap.h:109-112` 的 V_SPI 引脚、`HR_C6000.cpp:103-114` 的 `readDmrAmbe/writeDmrAmbe`（使用 `SOUND` op mode），以及 `radio_UV3x0.cpp:32-35` 把 V_SPI 设备传入 C6000。**这就是 AMBE 帧需要的新增硬件通路，与 PCM 无关。** 这些改动已编译通过，尚需实测验证。
- **I2S3（PCM）**：**I2S3 全双工**，`SPI3` 外设，8 kHz，Philips 标准，`I2S_DATAFORMAT_16B_EXTENDED`，`I2S_MODE_SLAVE_RX`，`I2S_FULLDUPLEXMODE_ENABLE`，CPOL high（`Core/Src/main.c:463-471`）。
  - 引脚（`Core/Src/stm32f4xx_hal_msp.c:358-361`）：`PA15 → I2S3_WS`、`PC10 → I2S3_CK`、`PC11 → I2S3_ext_SD`、`PC12 → I2S3_SD`。
  - DMA：全双工，I2S3 扩展 TX 用 DMA1 Stream5 Channel2，SPI3 RX 用 DMA1 Stream0 Channel0（`hal_msp.c:386,404`）。
  - `sound.c:355-359` 把 8 kHz 解码 PCM（160 字节/缓冲）写到 I2S 左声道；`sound.c:442-446` 从 I2S 左声道取麦克风 PCM。右声道不使用/为副本。
  - 初始化还在 `main.c:187` 的 `MX_I2S3_Init()` 中调用。
- OpenGD77 的 HR-C6000 初始化里涉及 I2S/vocoder 的寄存器包括 `0x00=0x2A`（reset codec/vocoder/I2S）、`0x06=0x20`（vocoder 输出到 universal interface）、`0xE0=0xC9`（codec enabled、LineIn1、LineOut2、I2S slave）等（`HR-C6000.c:183,2778,2849,2872`；AetherDX 的 `HR_C6000_UV3x0.cpp:76,78,150,198,234` 也有相同注释/设置，但还没有接 DMR 语音 PCM 通路）。细节需在实施时逐项对比，不能只加音频驱动。

#### AetherDX 当前 UV380 的做法

- 输入：`SOURCE_RTX` = STM32 ADC2 通道 13，`SOURCE_MIC` = STM32 ADC2 通道 3（`platform/drivers/audio/audio_MDx.cpp:109-110`）。ADC 音频驱动使用 `ctx->sampleRate` 设置采样触发（`platform/drivers/audio/stm32_adc.cpp:278`），并非固定 8 kHz。
- 输出：UV380/DM-1701 的 `SINK_SPK` 使用 HR-C6000 内部 DAC 的音频流驱动 `Cx000_dac_audio_driver`（`audio_MDx.cpp:99`，`platform/drivers/audio/Cx000_dac.cpp`）；`Cx000dac_start()` 通过 `c6000->sendAudio()` 每 32 样本写一次 DAC FIFO（`Cx000_dac.cpp:91-105,172-206`），要求流缓冲大小是 32 样本的整数倍（`Cx000_dac.cpp:182`）。`SINK_RTX` 当前用 STM32 PWM 驱动，不是 codec PCM 通路。
- 目前 AetherDX 没有 I2S3 驱动，`pinmap.h` 也没有定义 PA15/PC10/PC11/PC12 的 I2S 功能（工作区只新增了 V_SPI 的 PB12–PB15）。PA15 默认是 JTAG TDI，若使用 I2S3 需确认调试口只用 SWD。
- AetherDX 的 80 样本/10 ms AMBE 缓冲与 `Cx000dac` 的 32 样本 FIFO 粒度不一致，接入时需要重分块或环形缓冲；这是软件可处理的，不是硬件障碍。

**判断**：I2S3 是 OpenGD77 的 PCM 实现路径，不是 UV380 DMR 语音的绝对前提。AetherDX 的 ADC 输入与 C6000 内部 DAC 输出在硬件/驱动能力上可承载 8 kHz 16-bit PCM（C6000 DAC 当前就以 32 样本块输出，ADC 采样率可配置），且 C6000 内部 DAC 已用于蜂鸣/语音提示。推荐先验证“AMBE 解码 PCM → 现有音频流 → C6000 DAC”和“ADC 麦克风 → AMBE 编码”是否满足 DMR 的 30 ms 时隙/60 ms 帧节拍与延迟；若不满足（例如采样时钟不精确、DMR 模式下 C6000 的 DAC/I2S 路由冲突），再新增 I2S3 全双工驱动。**AMBE 帧本身必须走 V_SPI/SPI2；该硬件通路已在工作区并行加入，但尚未验证。** PCM 通路与 V_SPI 是两回事，不要混为一谈。

---

## 3. 依赖与风险

### 3.1 法律与再分发

- **donor 二进制不可再分发**：它来自 TYT 原厂固件，既不是 OpenGD77 有权许可的代码，也不是 AetherDX 可发布的内容。用户必须自己拥有对应电台并自行提供官方固件；仓库、release、CI 缓存、Docker 镜像、文档附件都不能带。
- **维护者许可的范围**：用户报告维护者同意自用和开源再发布 OpenGD77 源码；这能解决 OpenGD77 源码的使用问题（是否覆盖 AetherDX 的 GPL 发布仍需项目层面留存证据），但**不能**把原厂固件/AMBE 算法/第三方 AMBE 数据变成可再分发。OpenGD77 源码本身带“禁止商业使用”条款，与 GPL-3.0-or-later 存在兼容性张力；本报告只记录用户报告的事实，不把它解释成对下游的额外授权。
- **原厂固件的 EULA 与 AMBE 专利/许可**：从官方固件提取代码可能受原厂许可、反规避/逆向条款以及 DVSI/AMBE 专利约束。即使技术上能合并，发布带 donor 的固件也可能侵权。AetherDX 的公开产品路线应以“无 donor、无原厂代码”为默认。
- **代码层**：OpenGD77 的 `codec.c` 所含 AMBE 相关表和位处理可能属于第三方/原厂数据（见 1.5）。在确认其来源和许可前，不要复制。

### 3.2 二进制 ABI / 地址 / 版本

- 必须固定在 `0x0807537C`；段内三个入口偏移固定为 `+0x130`/`+0x4E8`/`+0x5D8`（`codec.h:51-53`）。AetherDX 若把 section 放到其他地址，或把普通代码放进这段，二者都会失败。
- 调用约定是手写寄存器/栈 ABI（`codec_interface.c` 的 `asm volatile`），没有符号重定位。不能简单用“API 相近”的第三方 AMBE 库替换，除非写 ABI 适配层。
- donor 片可能含对段外 flash/RAM 的绝对引用，依赖官方固件或 OpenGD77 的布局（见 2.2）。需反汇编/实测确认；这是“看起来能链接但运行时崩溃”的最大风险之一。
- `codecIsAvailable()` 只检查首字，不校验版本、长度、ABI；不同官方固件版本可能造成静默错误/崩溃。AetherDX 的合并脚本应加哈希/版本白名单，默认拒绝不认识的 donor。

### 3.3 CPU / RAM / 实时性

- AMBE 状态/配置缓冲共 **0x7EC + 0x2000 + 0x100 = 0x28EC = 10,476 字节**（`codec.h:43-45`、`codec.c:731-733`）。OpenGD77 把这些放在 RAM；AetherDX 的 `.data/.bss` 默认在 64 KiB CCM（`linker_script_MDx.ld` 注释/`smallram`），是否还有 10 KiB 余量需在目标构建检查；也可以按项目约定放主 RAM/堆，但要避免与 128 KiB 堆和线程栈冲突。
- 包装层自身还会占栈：`initFrame()` 内有 `tmpFrame[4][24]`、`gout[0x18]`、`product[115]` 等（`codec.c:1099-1104`），连同调用链约数百字节到约 1 KiB；AMBE 二进制自身的栈/耗时未在源码中给出。解码时每 60 ms 需 6 次 `AMBE_DECODE`（每次 80 样本），编码时每 9 字节 2 次 `AMBE_ENCODE` + 1 次 ECC，实时约束与 OpenGD77 相同且都必须验证。
- OpenGD77 在同一颗 STM32F405 上能实时运行，说明芯片算力与该二进制匹配；但 AetherDX 还运行 UI、M17、音频线程等，需在目标上实测最坏情况（尤其 RX 解码 + 音频回调 + C6000 中断同时发生时），不能只以“同芯片”推断。
- 8 kHz/10 ms 缓冲、60 ms 帧、120 ms 预缓冲/300 ms 总缓冲（1.3 节）是必须保持的节拍；AetherDX 的音频流默认可能以不同帧长启动，接入时要显式配置采样率、重分块和丢弃策略，避免欠载/溢出和静音插入。

### 3.4 没有 donor 时能做到什么

- 可做：DMR 物理层/LC/呼叫显示/状态机、HR-C6000 配置、静音或占位 AMBE 帧的收发、FM 正常使用；**不能**有可听语音，也不能声称“DMR 语音支持”。
- `dmrDisabled`/门控设计可参考 `applicationMain.c:433`：没有经过验证的 codec 时，UI 可隐藏/禁用 DMR 语音，或仅允许无语音的 DMR 控制功能。不要把不完整的 codec 伪装成语音可用。
- 不应把 `codec_bin`、原厂段、或任何 donor 镜像放进公开仓库或 CI 用来“测试通过”；测试应使用静音帧/模拟 ABI 桩。

---

## 4. 其他路线（简要）

1. **OpenGD77 包装 + 合法 AMBE 库**：保留/重写 wrapper，但后端换成有明确许可的 AMBE 实现（或授权 SDK/硬件）。前提是该库能匹配寄存器/栈 ABI（或写适配层）、许可允许 AetherDX 再分发，且通过音质/实时性测试。此路线不需要原厂固件。
2. **开源社区 AMBE 实现**：`mbelib`、`blip25-mbe` 等可作研究/实验参考，但要注意：
   - 它们通常面向 AMBE 解码/合成，完整 DMR 编解码能力、音质与稳定性需逐一验证；
   - AMBE/DVSI 专利与许可问题不会因为源码开源而消失，商业分发/预编译发布前需法律评估；
   - 许可证需与 GPL-3.0/AetherDX 兼容，并保留原声明。项目现有旧版 OpenGD77 文档中的 `mbelib.c` 仅做 ECC/解包，不是完整声码器，不能直接当成 DMR 语音实现。
3. **热点/主机侧 voice**：MCU 只做 HR-C6000 DMR 帧桥，把 27 字节 AMBE 帧经 USB/串口交给主机（MMDVMHost 等）处理；主机侧使用其自己的合法 codec。这样固件不含 AMBE，但电台单独不能说话，且需要热点/串口支持。AetherDX 若走这条，可避免 donor 和 MCU 算力/ABI 风险。
4. **外部声码器硬件/授权 SDK**：AMBE3000/AMBE+2 一类模块或 DVSI 授权方案；需要额外硬件/BOM/许可，不应在本任务里引入。
5. **不使用原厂固件的“无语音 DMR”**：上述路线都不可行时，保持 DMR 控制/显示功能、语音静音；公开版明确限制。

### 4.1 开源 AMBE 与原厂 donor 的实际差别（2026-12 补充调研）

结论先说：**空口和协议层没有差别**，只要编解码器按 AMBE+2（3600×2450）正确生成/接收
49 bit 码流，对讲机就能和商用 DMR 互通；差别集中在声音、收/发是否齐全、资源占用和
发布许可。以下数值和自述来自公开资料，**尚未在 UV380 上实测**。

| 维度 | 原厂 donor（OpenGD77 方式） | 开源 AMBE |
|---|---|---|
| 语音音质/音色 | 原厂 AMBE 实现，与商用机/原厂固件的音质预期一致 | `mbelib` 是逆向近似解码器，公开使用反馈普遍认为比 DVSI 参考差，女声/高音更明显；`blip25-vocoder` 声称与参考声码器 bit-exact，但尚未在本硬件验证 |
| 编解码方向 | 收/发都有（原厂声码器完整） | `mbelib 1.3.0` 头文件只有解码/合成入口，没有编码；`blip25-vocoder` 支持编码+解码 |
| 弱信号/丢帧处理 | 原厂原有处理，OpenGD77 长时间实机使用 | `mbelib` 有基础丢帧重复；`blip25` 声称带 concealment，均需实测 |
| MCU 资源与实时性 | 固定 codec 段 `0x48BB0`（297,904 B）+ OpenGD77 的小型状态缓冲；经过 30 ms 突发节奏验证 | `mbelib` 是 C/浮点实现，体积可能较小但音质/速度待测；`blip25-vocoder` 是 Rust 实现，目前没有 UV380/STM32F405 现成移植，实时性和内存未知 |
| 实机工作量 | 本地空出固定 flash 段、合并 donor、接 PCM/缓冲；OpenGD77 已有可对照实现 | 需要把开源实现移植到 Cortex-M4F、做定点/内存优化、补齐 PCM/缓冲并验证；没有现成 UV380 方案 |
| 仓库/发布 | **donor 不能进入仓库、CI 或预编译镜像**；只能用户自备原厂固件，本地生成测试镜像 | 代码许可本身较宽松（`mbelib` ISC、`blip25` MIT），理论上可用于公开固件；但 AMBE 专利/声明问题不会消失（详见下） |
| 主要风险 | 原厂二进制的再分发限制、固定地址/ABI 与固件版本绑定、二进制不可审计 | `mbelib` 的音质与无编码能力；`blip25` 的专利声明（其 PyPI 页面注明 US8359197，2028-05-20 前有效，并定位为 research/interoperability study）、MCU 移植风险 |

**对当前 AetherDX 的实用判断：**

- 如果目标是“自己的 UV380 上得到接近原厂、并且以后能收也能发语音的 DMR”，
  **donor 是最稳的路径**：声码器已存在且经过此硬件验证；只是不能随仓库/预编译
  固件发布。请把你自己的 MD-UV380 原厂固件文件放在本地，后续由 AetherDX 本地
  合并，不纳入公开版本。
- 如果坚持完全不使用原厂 donor：
  - **只做接收语音**：可以评估 `mbelib`（C、ISC、解码端现成），但接受它只是近似
    声码器，音质和女声表现会与原厂不同；而且它不能承担发射语音。
  - **要完整收发语音**：则需要 `blip25-vocoder` 一类同时有编码器的实现，或者授权
    声码器/外部硬件。`blip25` 的 bit-exact 和 Rust 实现目前还不能直接等同于
    STM32F405 实时可用，必须先做移植与基准测试。
- **DMR 数据/显示链不受影响**：CC、TS、LC、通话显示和以后再做的 UI 适配，仍可由
  现有数据路径完成，不必先决定声码器；只有“听到声音/发出声音”取决于上述选择。

参考（外部资料，2026-12 查阅）：[mbelib 头文件（ISC，只有解码接口）](https://raw.githubusercontent.com/szechyjs/mbelib/master/mbelib.h)、
[GopherTrunk DMR voice quality 记录（mbelib 近似性与女声问题）](https://github.com/MattCheramie/GopherTrunk/blob/544b091888bfea76889ab61d484f212550e4454a/docs/dmr-voice-quality.md)、
[mbelib-neo issue #219（与 AMBE-3000 的波形相关性及已知不完整项）](https://github.com/arancormonk/mbelib-neo/issues/219)、
[blip25-vocoder PyPI（bit-exact 声明、编码/解码、专利说明）](https://pypi.org/project/blip25-vocoder/)、
[mbelib-neo 仓库](https://github.com/arancormonk/mbelib-neo)。这些是外部项目自述/社区记录，不是本项目的实测结论。

**不建议**把“用户本地合并原厂 AMBE”做成默认/预编译发布方案；它只能作为用户自担责任的本地实验选项，且必须与仓库/发布物彻底隔离。

---

## 5. 分阶段计划与决策点

### 阶段 0：许可与布局决策（无代码风险）

- 归档用户与 OpenGD77 维护者的书面许可；确认项目是否接受“基于 OpenGD77 源码 + 仅自用 donor”的边界。
- 确认 `codec.c` 的 AMBE 数据/`g2312`/`initFrame` 来源与可用范围；未确认前不复制。
- 决定公开构建是否允许“固定占位段”（297,904 字节）以预留地址，还是仅本地启用。
- 决定 DMR 无 codec 时的 UI 行为（禁用 DMR 语音 / 仅显示呼叫 / 允许静音）。

### 阶段 1：DMR 传输与无语音状态机（不需要 donor）

- 按现有 DMR 文档推进 HR-C6000 DMR 模式、SPI 27 字节 AMBE/12 字节 LC 读写、30 ms 时隙/呼叫状态机。
- 用静音/占位 AMBE 帧验证空口互通；在 AetherDX 中建立 codec 可用性门控，未合并 donor 时明确无语音。
- 验收：两台 DMR 设备能识别呼叫/LC/时隙；语音内容可为静音；FM 无回归。

### 阶段 2：PCM 音频通路（仍不需要 donor）

- 优先复用 AetherDX 现有 8 kHz 麦克风 ADC 与 C6000 内部 DAC 流（`Cx000_dac`），为 AMBE 的 80 样本/10 ms 缓冲做重分块和预缓冲；验证 TX/RX 双工与延迟。
- 若现有路径的时钟/时隙无法满足，再新增 I2S3 全双工驱动（PA15/PC10/PC11/PC12，8 kHz，16-bit extended）并对照 OpenGD77 的 C6000 寄存器配置。
- 验收：8 kHz PCM 连续发送/接收，10 ms 缓冲不欠载/溢出；DMR 模式下无 FM/提示音路径冲突。

### 阶段 3：本地 donor 支持（opt-in，不发布）

- 实现 AetherDX 自己的 UV380 codec section 链接布局与空白占位（0x0807537C、0x48BB0、链接 `ASSERT`）。
- 编写本机合并脚本：输入官方固件和原始 `_bin`，校验哈希/签名、提取固定偏移、写入 0x6937C，输出本地镜像，再 `radio_tool --wrap`；不把 donor 纳入 git/CI/release。
- 接入 wrapper（若许可/ABI 允许），配置 AMBE 状态缓冲、线程/优先级与缓冲策略；加 `codecIsAvailable` 等价门控和更强的版本校验。
- 反汇编/实机验证 donor 片段不依赖 OpenGD77 以外的绝对地址；验证 ABI、入口偏移、双工/切时隙、丢帧/静音。
- 验收：本地合并后 DMR 语音收发可与商用 DMR 互通；无 donor 的构建仍可启动、FM 正常且明确无 DMR 语音。

### 阶段 4：替代 codec（如政策不允许 donor）

- 换成合法 AMBE 库/SDK/外部声码器，或热点主机侧 voice；重新验证许可证、实时性、音质和 UI 限制。
- 在任何情况下都不把“无语音/无 AMBE”宣传成 DMR 语音支持。

### 需要项目拍板的决策点

1. **法律边界**：公开项目是否接受“用户自备原厂固件”的可选功能；维护者许可能否覆盖 AetherDX 的 GPL 分发并留有书面证据。
2. **donor 路线 vs 不发布 donor**：是否投入阶段 3，还是直接走阶段 4/热点路线。
3. **音频路线**：优先验证现有 ADC + C6000 DAC；仅在验证失败时新增 I2S3。
4. **ABI 复用**：是否接受 OpenGD77 的寄存器/栈 ABI 作为兼容接口，还是定义 AetherDX 自己的 codec 抽象再适配。
5. **源码来源**：`codec.c` 数据表/`g2312`/`initFrame` 及 OpenGD77 许可在 GPL 项目中的处理方式。

---

## 6. 对 AetherDX 的具体改动清单（建议，不涉及本次修改）

1. **链接**
   - 给 MD-UV380 单独准备链接脚本（或在共享 `linker_script_MDx.ld` 中按 target 条件），新增固定段：起址 `0x0807537C`、大小 `0x48BB0`，空白填充；加 `ASSERT` 检查前置代码不越过 0x6937C、后置内容不越过 0x080E0000。
   - 不要影响 MD-380/MD-9600/DM-1701 等其他使用同一链接脚本的目标；不要复制 OpenGD77 的 976 KiB flash 划分。
   - 仅当启用 DMR 构建时加入该段，保持无 DMR 构建体积不变。
2. **构建/合并**
   - 新增本地脚本（建议放 `scripts/`）：校验官方固件哈希/版本/目标段签名 → 读取固定片段 → 写入原始 `_bin` 偏移 `0x6937C` → 检查长度/边界 → 生成 `*_donor_bin`；`radio_tool --wrap` 作用于合并后的原始 bin。
   - 用显式 meson option/环境变量开启，默认关闭；CI、发布脚本、预编译产物不得带 donor；输出文件名/目录明确标识本地实验产物。
   - 若在 `meson.build` 中加入自定义 target，只允许作为可选的本地步骤，不能把 donor 路径写进任何默认构建变量。
3. **运行时/音频**
   - 在 DMR 模式入口增加 codec 可用性/版本校验（至少首字 0x4FF0E92D + 入口/长度/哈希）；失败时关闭 DMR 语音并提示。
   - V_SPI/SPI2 通路已在工作区并行加入（`c6000_vspi`、`readDmrLc/writeDmrLc`、`readDmrAmbe/writeDmrAmbe`）；需要编译并验证其页地址/时序与参考树一致（V_SPI 页 0x03 的 27 字节 AMBE、U_SPI 页 0x02 的 12 字节 LC），以及 5.25 MHz 下是否满足 30 ms 时隙。该工作未在本次分析中编译。
   - 若复用 OpenGD77 wrapper：保留其版权/许可头与 REUSE 登记，新增 `CONFIG_` 门控；不要复制 `codec.c` 中未确认来源的表/位处理。
   - 先以现有 ADC + Cx000 DAC 流做 8 kHz PCM 通路验证；需要时新增 I2S3 驱动并补充 `pinmap.h`（PA15/PC10/PC11/PC12），处理 PA15 与 JTAG 的冲突。
   - 明确 AMBE 80 样本/10 ms 与 `Cx000dac` 32 样本 FIFO 的重分块、预缓冲（12 个 160 字节缓冲 = 120 ms）和超时静音策略。
4. **文档/合规**
   - 将维护者许可答复归档（单独文件或 issue 链接），在本文件和复用的 OpenGD77 源文件旁保留原始许可声明。
   - 在 README/构建说明中写清：公开固件不含 AMBE；本地 donor 合并仅为自用实验；不提供、不下载官方固件。

---

## 7. 参考与核对范围

### 参考树（只读）

- `README.md:10-11`（AMBE 不在源码、由官方固件合并）
- `license.txt`（BSD-3-Clause + 非商业条款）、各源文件头版权/许可声明
- `application/include/dmr_codec/codec.h:37-58`（固定地址、长度、入口）
- `application/source/dmr_codec/codec.c:33,677,695,731-738,1065-1159,1227-1269`
- `application/source/dmr_codec/codec_interface.c:35-172`
- `application/source/dmr_codec/codec_bin.S:28-29`
- `application/source/linkerdata/readme.txt:1-3`
- `prepare.bat:3-6`、`prepare:3-6`
- `STM32F405VGTX_FLASH.ld:70,156-160`
- `tools/opengd77_stm32_firmware_loader.py:717-867,883-930,940-1015`
- `application/source/applicationMain.c:433`
- `application/include/functions/sound.h:71-73`、`application/include/interfaces/i2s.h:36-44`
- `application/source/functions/sound.c:272-476`
- `application/source/hardware/HR-C6000.c:66,183,1161,1466,1777-1816,2533,2778-2872`
- `Core/Src/main.c:187,463-471`、`Core/Src/stm32f4xx_hal_msp.c:358-361,386,404`
- `Core/Inc/main.h:111-118,167-174`（U_SPI PE2–5 与 V_SPI/SPI2 PB12–15 引脚）
- `application/source/interfaces/spi.c:211-273,275-340`（SPI0 bit-bang、SPI1=SPI2 硬件）
- `application/source/hardware/HR-C6000.c:672,1161,1772,1777,1799`（LC 走 SPI0 页 0x02，AMBE 走 SPI1 页 0x03）

### 目标树（含并行驱动改动，已编译、未上机）

- `meson.build:475-494,839-846,963-968,1044-1052,1119-1122,1174-1181`
- `platform/mcu/STM32F4xx/linker_script_MDx.ld:59-69,154-188`
- `platform/drivers/NVM/nvmem_settings_MDx.c:64`
- `scripts/flash_uv380.sh:20,117-137,191`
- `platform/drivers/audio/audio_MDx.cpp:63-155`、`platform/drivers/audio/Cx000_dac.cpp:13,91-105,172-206`
- `platform/targets/MD-UV3x0/hwconfig.c:30,75,84`、`platform/targets/MD-UV3x0/pinmap.h:96-112`
- `platform/targets/MD-UV3x0/platform.c:64-72`（V_SPI/SPI2 初始化，已编译、未上机）
- `platform/drivers/baseband/HR_C6000.h:36-138,372`、`HR_C6000.cpp:36,91-114`（DMR LC/AMBE API，已编译、未上机）
- `platform/drivers/baseband/HR_C6000_UV3x0.cpp:76,78,137-176`（DMR 模式更新，已编译、未上机）
- `platform/drivers/baseband/radio_UV3x0.cpp:32-35`（C6000 传入 V_SPI，已编译、未上机）
- `build_cm4/openrtx_mduv3x0_bin`、`build_cm4/openrtx_mduv3x0_wrap`（并行改动前的构建，尺寸仅作量级参考）

### 本次未验证 / 待验证

- 官方固件 donor 片段的实际反汇编、段外绝对引用、版本差异、ABI 细节；
- AetherDX 目标板上 8 kHz ADC/C6000 DAC 路径在 DMR 模式下的实际延迟、时钟精度和干扰；
- C6000 DMR 模式下内部 DAC 与 I2S 路由是否互斥；
- 现有 AetherDX 构建的 CCM/RAM 余量（本次未取得 `arm-none-eabi-size` 输出）；
- OpenGD77CPS 的合并逻辑（不在参考树内，仅以 firmware loader 为证据）。
