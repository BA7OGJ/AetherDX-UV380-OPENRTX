<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenGD77 DMR 解析与 AetherDX 抽取方案

> 只读分析文档，面向 AetherDX / OpenRTX（UV380：STM32F405 + HR-C6000 + AT1846S）。
>
> 参考仓库：`D:\tyt uv380\opengd77-ref\OpenGD77`，`main`，commit `b843c1f`（2022-05-19）。
>
> 目标工作区：`D:\tyt uv380\openrtx\OpenRTX`，分析时间 2026-12-15。
>
> 分析方式：静态阅读源码与仓库资料；**未编译、未运行固件、未修改参考仓库、未修改目标源码、未 commit**。本文只新增文档。
>
> 引用约定：`firmware/...`、`tools/...` 指 OpenGD77 参考仓库；`openrtx/...`、`platform/...`、`meson.build` 指 AetherDX/OpenRTX 工作区。行号均指 `b843c1f` 中对应文件。另，分析时工作区已出现**未跟踪（不在 HEAD）的** `openrtx/include/protocols/DMR/` 与 `openrtx/src/protocols/DMR/` 文件（如 `BPTC19696.c`、`DMRCRC.c` 等，文件名与本文建议略有差异）；分析当时未见它们接入构建，随后可能已由并行任务修改 `meson.build`/`tests`。本文按 HEAD 现状评估，若这些都是并行进行的阶段 0 产物，提交前应按第 5 节审查许可与测试。

> **2026-12-15 更新：MD-UV380 专用源码已存在。** 本文第 1-6 节基于 2022 年的 `b843c1f`（仅 GD-77/DM-1801/RD-5R，MK22）。OpenGD77 官方后来已发布 MD-380UV/RT-3S/DM-1701 的 STM32F405 源码（R20260131，包内路径 `OpenGD77_MDUV380_DM1701_20260130`）。其中 `application/source/hardware/HR-C6000.c`、`application/source/functions/trx.c`、`application/source/dmr_codec/` 与 `application/source/functions/hotspot.c` 才是 UV380 的直接参考，硬件与 AetherDX 同为 STM32F405 + AT1846S + HR-C6000。
>
> 复用前必须注意两点：
>
> 1. 新版 OpenGD77 的文件头是 BSD-3-Clause 加第 4 条“禁止商业使用”，与 AetherDX 的 GPL-3.0-or-later **不兼容**，不能直接复制进本仓库。2022 快照中的热点 FEC 文件是 GPL-2.0-or-later，因此此前 `protocols/DMR/` 的抽取仍然成立。若要使用新版普通 DMR 的 HR-C6000/状态机/UI 实现，只能参考其中的硬件事实和时序自行重新实现，或者先取得 OpenGD77 作者对相关文件的兼容许可。
> 2. 新版源码仍**不包含 AMBE 声码器代码**。它要求用户通过 OpenGD77 CPS 从自己机器的原厂固件中提取 AMBE donor，再在刷机时合并进固件。UV380 与 AetherDX 同为 STM32F405，可以研究“用户本地提供 donor、本地生成带 AMBE 固件”的方案，但 AetherDX 仓库和预编译固件中不能包含该二进制；公开版若要支持 DMR 语音，仍需合法 AMBE 来源。
>
> 参考：[OpenGD77 R20260131 sources_and_tools](https://opengd77.eu/index.php?dir=MDUV380_DM1701_RT3S_RT84/R20260131/sources_and_tools/)、[OpenGD77 用户指南](https://github.com/LibreDMR/OpenGD77_UserGuide/blob/master/OpenGD77_User_Guide_CN.md)。本地解压参考副本为 `D:\tyt uv380\opengd77-ref\OpenGD77-MDUV380-20260131\OpenGD77_MDUV380_DM1701_20260130`。
>
> **2026-12-15 许可确认：** 用户就“仅自用电台并重新发布开源”向 OpenGD77 维护者询问，维护者答复可以自由使用。因此 AetherDX 改为直接复用 OpenGD77 MD-UV380 源码推进 DMR 移植，不再走逐行 clean-room 重写；复用文件保留原版权声明与许可证文本，并在本项目文档中记录来源和许可确认。该确认仅覆盖 OpenGD77 项目有权许可的代码，不覆盖从原厂固件提取的 AMBE donor 二进制或其他第三方组件。

---

## 0. 结论速览

| # | 结论 | 关键依据 |
|---|---|---|
| 1 | OpenGD77 的“普通 DMR”和“热点 DMR”是**两条不同的路径**，没有共用一套软件 DMR 协议栈。前者把 DMR 物理层、时隙、FEC、LC/CRC 处理交给 **HR-C6000 硬件**；MCU 主要做寄存器控制、时隙状态机、AMBE 数据搬运与呼叫过滤。后者是 **MMDVM 串口帧桥**，MCU 软件里才有 BPTC/Hamming/RS129/LC/嵌入数据等 FEC 模块。 | `firmware/source/hardware/HR-C6000.c:285`、`:817`、`:951`、`:1432`；`firmware/source/hotspot/uiHotspot.c:2247`；普通 DMR 的 `trx.c`/`HR-C6000.c` 中没有任何 `BPTC`/`Hamming`/`RS129` 调用 |
| 2 | 普通 DMR 的 FEC、交织、色码/时隙/CRC、LC 解析等**不在 MCU 软件里**。MCU 只通过 SPI 写 12 字节 LC、读写 27 字节 AMBE 数据，并设置 DMR 数据帧类型/时隙寄存器。 | `firmware/source/hardware/HR-C6000.c:767`（读 27 B AMBE）、`:1104`（写 27 B AMBE）、`:1122`（写 LC）、`:1144`（设置 data type）；普通 DMR 源文件中无 BPTC/Hamming/RS129 调用 |
| 3 | **AMBE 是最大的法律与工程阻塞点**。普通 DMR 的 AMBE 编解码由 MK22 MCU 上运行的、从 AT 固件提取的二进制代码完成（固定地址 `0x54319`/`0x53E70`/`0x54228`），`mbelib.c` 只做 AMBE 位解包/ECC，不是完整声码器。AetherDX 现在只有 Codec2，不能替代 AMBE+2。 | `firmware/include/dmr_codec/codec.h:30-32`；`firmware/source/dmr_codec/codec.c:87,109,151,174,188`；`firmware/source/dmr_codec/codec_bin.S:18-22`；`firmware/linkerdata/readme.txt`；目标 `openrtx/src/core/audio_codec.c:211,301` |
| 4 | 热点协议模块大多源自 **MMDVM/MMDVM_HS**，文件头为 **GPL-2.0-or-later**，与 GPL-3.0-or-later 目标兼容；但 `dmrUtils.c` 的源文件头只写 **GPL-2.0-only**，不能直接并入 GPLv3。另有 OpenGD77 README 的“仅限业余/教育、禁止商业”附加文字与 GPL 冲突，以及原厂提取物，因此**不能把 OpenGD77 当成干净的 GPL 来源整体复制**。 | `firmware/source/hotspot/dmrUtils.c:6-13`；其余热点文件例 `BPTC19696.c:2-20`；`README.md:52-53`；`firmware/readme.md:1-3`；`firmware/linkerscripts/...`（codec 二进制地址） |
| 5 | AetherDX 目前只有 DMR 的**字段/占位**：`rtx.h` 有 `OPMODE_DMR`，CPS 有 `dmrInfo_t`/`dmrContact_t`，UI 有 “DMR”/“DMR RX/TX” 占位，语音提示有 DMR 字符串，但 **`rtx.cpp` 没有 `OpMode_DMR` 分支**，`HR_C6000` 驱动没有 DMR 数据/LC/中断 API，`radio_UV3x0.cpp` 的 DMR 分支未调用 `C6000.dmrMode()`，且 TX 路径没有 DMR 分支。 | `openrtx/include/rtx/rtx.h:69-74`；`openrtx/src/rtx/rtx.cpp:143-157`；`platform/drivers/baseband/radio_UV3x0.cpp:103-107,205-230`；`platform/drivers/baseband/HR_C6000.h`；`platform/drivers/baseband/HR_C6000_UV3x0.cpp:126-148` |
| 6 | 热点路径的 FEC 模块有**单元测试/协议实现价值**，但不等于普通 DMR 的运行时依赖；普通 DMR 只需要其中的常量（`dmrDefines.h` 的 FLCO 等）。热点路径的 `DMRSlotType`、`DMRShortLC` 在当前代码里基本未启用/仅占位。 | `uiHotspot.c:1216`（SlotType 调用被注释）、`:2009-2021`（ShortLC 空实现）、`:2372`；热点模块调用链见第 4 节 |
| 7 | OpenGD77 当前快照**没有 DMR SMS/文本消息实现**。有的是 LC 嵌入的 Talker Alias/GPS、LastHeard、联系人/组呼/个呼、MMDVM QSO Info（显示用）。因此“短信”部分必须另行设计，不能声称可从 OpenGD77 抽取。 | 全仓库 `SMS/sms` 检索无实现；`uiHotspot.c:2024` 的 QSO 信息；`uiUtilities.c:773` 的 DMR GPS 嵌入数据 |
| 8 | 推荐路线：**先把协议/FEC 做成可测试的独立模块，再做 HR-C6000 DMR 硬件通路，再做呼叫/LC，最后才攻 AMBE**。若 AMBE 没有合法来源，最多做到“能显示呼叫、能收发 LC/控制帧、不能听语音”的阶段 2，不应把不完整 codec 伪装成 DMR 语音支持。 | 第 3、6 节分阶段路线与验收指标 |

---

## 1. 两条 DMR 路径的架构对比

### 1.1 总览

| 维度 | 普通 DMR（手台对讲） | 热点 DMR（MMDVM 串口桥） |
|---|---|---|
| 入口 | 频道模式/`trxSetFrequency` → `trxSetModeAndBandwidth(RADIO_MODE_DIGITAL)` | USB CDC 收到 `0xE0` 帧 → `USB_MODE_HOTSPOT` → `handleHotspotRequest()` |
| 业务形态 | DMO 直通/集群（RMO）语音、私呼/组呼、LastHeard | MMDVMHost/BlueDV 通过串口喂入/取出 DMR 突发帧 |
| 射频/基带 | AT1846S 调谐，HR-C6000 做 DMR 物理层/时隙/帧处理 | 同样使用 AT1846S + HR-C6000，但基带数据由 MMDVM 帧桥转换 |
| DMR FEC | **HR-C6000 硬件内部完成**，MCU 不跑 BPTC/Hamming/RS129 | **MCU 软件完成**部分 FEC/LC/EMB（用于 MMDVM 帧与 C6000 之间的转换） |
| AMBE | MCU 上运行的专有提取二进制 `AMBE_DECODE/ENCODE` | MCU 不进行语音编解码；27 B AMBE 原样进出，Host 侧处理 |
| LC/呼叫 | 从 C6000 页 0x02 读 12 B LC；TG/PC 过滤；TX 写 12 B LC | `DMRFullLC_decode/encode`、`DMREmbeddedData`、`DMRShortLC` 等软件模块；`DMRSlotType` 当前未启用 |
| 状态机 | `DMR_STATE_*` + 30 ms timeslot 中断 | `HOTSPOT_STATE_*` + MMDVM 帧状态机，不共用普通 DMR 状态机 |
| 代码复用 | 仅复用 `dmrDefines.h` 的常量/枚举（如 FLCO） | 使用独立的 `hotspot/*.c` 模块；普通 DMR 路径不调用它们 |

### 1.2 谁负责什么

**普通 DMR：**

- **HR-C6000**：DMR 物理层与链路层处理（同步、TDMA 时隙、语音/数据帧、LC 编解码、CRC/FEC、交织、接入策略、色码/时隙硬件过滤、repeater wake-up 等），并提供 SPI 接口给 MCU 读写 AMBE 帧、LC 帧和配置/状态寄存器。依据：初始化写 `0x10=0x6E`（DMR Tier2/Layer2/Repeater/Slot1，`HR-C6000.c:81`）、`0x22=0x26/0x86`（vocoder）、`0x40=0xC3`（DMR Tx/Rx）、`0x50` 设置 data type；收发流程只用 12 B LC 和 27 B AMBE。
- **MCU（MK22）**：初始化/校准 HR-C6000 与 AT1846S；处理 PORTC 中断（SYS、TS、RX/TX）；运行 DMR 状态机与时隙同步；调用专有 AMBE 二进制编码/解码；AMBE 帧经 SPI 搬运；执行 CC/TS/TG/PC/RXG 过滤、LastHeard、TA/GPS；控制 PA、DAC、音频功放、语音提示；管理音频 I2S 缓冲。
- **AT1846S**：频率合成与模拟前端，数字模式下被设置为 DMR/12.5 kHz 路径；MCU 通过 I2C 配置；PA 开关和 DAC 由 MCU GPIO/DAC 控制（`trx.c:817-841`，AT1846S 寄存器在 `trx.c:1062-1150`）。
- **PA/频偏**：PA 使能与驱动 DAC 在 `trxActivateTx()`/`trxUpdate_PA_DAC_Drive()`；HR-C6000 的双点调制偏置/幅度通过 `trxUpdateC6000Calibration()` 写入（`trx.c:1026-1055`）。DMR 模式的 `setModOffset` 与 `setModAmplitude` 在 UV380 驱动中已有对应 API，但目标尚未接入 DMR 发送时序。

**热点 DMR：**

- **HR-C6000**：仍负责实际空口中的 DMR 物理层/时隙；MCU 通过页 0x04 配置 DMR 模式，通过页 0x02 提供/读取 LC，通过页 0x03 读写 27 B AMBE 数据。
- **MCU 软件**：把 MMDVM 帧中的 33 B 空中帧拆成 LC + 27 B AMBE；RX 时反向拼 Frame；计算/校验 Full LC、嵌入 LC、短 LC、CRC、数据 type；这些软件模块只服务热点桥，不改变 C6000 内部对真实空口帧的处理。
- **MMDVMHost/BlueDV**：通过 CDC 串口发送 `DMR_DATA2`、`DMR_SHORTLC`、`SET_CONFIG/MODE/FREQ` 等；`DMR_DATA1` 在单工热点上直接 NAK。

---

## 2. 普通 DMR 详细分析

### 2.1 文件清单（普通 DMR 相关）

> 行数为 `Get-Content.Count`（含空行）；括号内为许可证头（除单独说明外均为 GPL-2.0-or-later；“or-later”来自源文件的 “either version 2 ... or (at your option) any later version” 文字）。

| 路径 | 行数 | 字节 | 许可证头 | 职责 / 关键函数与行号 |
|---|---:|---:|---|---|
| `firmware/source/functions/trx.c` | 1547 | 48151 | GPL-2.0-or-later | 射频模式/频率/收发切换、AT1846S 校准、DMR CC/TS 入口。`trxSetModeAndBandwidth()` `:280`；`trxSetFrequency()` `:593`（DMO/RMO 自动判定 `:612-632`）；`trxSetRX/TX()` `:717/:725`；`trxActivateRx/Tx()` `:762/:809`（另一个编译分支 `:845/:890`）；`trxUpdateC6000Calibration()` `:1026`；`trxUpdateAT1846SCalibration()` `:1062`；`trxSetDMRColourCode()` `:1153`；`trxSetDMRTimeSlot()` `:1169`；`trxUpdateTsForCurrentChannelWithSpecifiedContact()` `:1174`；`trxEnable/DisableTransmission()` `:1438/:1447` |
| `firmware/source/hardware/HR-C6000.c` | 1703 | 57087 | GPL-2.0-or-later（Kai Ludwig/Roger Clark） | HR-C6000 初始化、寄存器序列、IRQ、时隙状态机、呼叫/CRC/CC/TS 过滤、AMBE 搬运。`HRC6000_init()` `:285`；初始化数据表 `:59-197`；`setMicGainDMR()` `:335`；`checkTimeSlotFilter()` `:340`；`checkTalkGroupFilter()` `:374`；`checkColourCodeFilter()` `:412`；`transmitTalkerAlias()` `:417`；`PORTC_IRQHandler()` `:467`；SYS 中断处理 `:817`；接收数据中断 `:621`（读 `0x51`/`0x5F`、LC、AMBE）；TS 中断状态机 `:951`；`init_digital_DMR_RX()` `:1307`；`init_digital()` `:1327`；`terminate_digital()` `:1337`；`setupPcOrTGHeader()` `:1391`；`callAcceptFilter()` `:1410`；`tick_HR_C6000()` `:1432`；任务 `fw_hrc6000_task()` `:1370` |
| `firmware/include/hardware/HR-C6000.h` | 75 | 2662 | GPL-2.0-or-later | DMR 状态枚举 `DMR_SLOT_STATE` `:44-48`、`WakingMode` `:50`、对外 API `:52-73` |
| `firmware/source/functions/codeplug.c` | 1362 | 44379 | GPL-2.0-or-later | 联系人/RX Group/DMR ID/中继唤醒次数读取。`codeplugRxGroupGetDataForIndex()` `:600`；`codeplugContactIndexByTGorPC()` `:695`；`codeplugContactsContainsPC()` `:741`；`codeplugContactGetDataForIndex()` `:981`；`codeplugGetUserDMRID()` `:1104`；`codeplugGetRepeaterWakeAttempts()` `:1315`；缓存初始化 `codeplugInitCaches()` `:1320` |
| `firmware/include/functions/codeplug.h` | 320 | 11624 | GPL-2.0-or-later | 频道 `struct_codeplugChannel_t` `:111-145`（`rxColor/txColor` `:132/134`、`rxGroupList` `:133`、`contact` `:136`、`flag2` `:138`）；RX Group `:147-153`；联系人 `:155-164`（`reserve1` 的 TS override 位 `:162`）；General Settings `:172-194` |
| `firmware/source/functions/settings.c` | 498 | 15460 | GPL-2.0-or-later | DMR 过滤/超时/热点的默认值。`micGainDMR` `:234`；`tsManualOverride` `:236`；`dmrDestinationFilter` `:240`；`dmrCcTsFilter` `:246`；`dmrCaptureTimeout` `:248`；`hotspotType` `:258`；`privateCalls` `:264` |
| `firmware/include/functions/settings.h` | 256 | 9599 | GPL-2.0-or-later | 设置结构体 `settingsStruct_t` `:58-106`；DMR 字段 `:76,:92-94,:97-98`；过滤器枚举 `:108-129` |
| `firmware/source/functions/voicePrompts.c` | 287 | 8009 | GPL-2.0-or-later | DMR 语音提示：从外部 Flash 读 AMBE 帧并 `codecDecode()`。`getAmbeData()` `:83`；`voicePromptsTick()` `:91`；`voicePromptsPlay()` `:253`；AMBE 数据缓冲 `:41,:47` |
| `firmware/include/functions/voicePrompts.h` | 93 | 3013 | GPL-2.0-or-later | 提示枚举（含 `PROMPT_DMR`、`PROMPT_TIMESLOT`、`PROMPT_COLORCODE_MODE` 等）`:21-74`；对外 API `:80-91` |
| `firmware/source/dmr_codec/codec.c` | 209 | 68566 | GPL-2.0-or-later | AMBE 编解码封装；实际声码器在提取二进制中调用。`codecInitInternalBuffers()` `:35`；`codecInit()` `:42`；`codecDecode()` `:54`；`codecEncodeBlock()` `:123`；`codecEncode()` `:202`；AMBE 调用地址/汇编 `:87,109,151,174,188` |
| `firmware/include/dmr_codec/codec.h` | 40 | 1328 | GPL-2.0-or-later | 固定地址 `AMBE_DECODE 0x00054319`、`AMBE_ENCODE 0x00053E70`、`AMBE_ENCODE_ECC 0x00054228` `:30-32`；API `:35-39` |
| `firmware/source/dmr_codec/mbelib.c` | 322 | 14354 | GPL-2.0-or-later（Copyright mbelib Author） | AMBE 3600x2450 位解包、Golay(23,12) ECC、PRNG 解调；**不是完整声码器**。`mbe_checkGolayBlock()` `:138`；`mbe_golay2312()` `:164`；`mbe_eccAmbe3600x2450C0()` `:199`；`mbe_eccAmbe3600x2450Data()` `:219`；`mbe_demodulateAmbe3600x2450Data()` `:261`；`prepare_framedata()` `:292` |
| `firmware/include/dmr_codec/mbelib.h` | 33 | 1323 | GPL-2.0-or-later | 上述 ECC/解包 API `:26-31` |
| `firmware/source/dmr_codec/codec_bin.S` | 22 | 926 | GPL-2.0-or-later（头） | 用 `.incbin` 引入 `linkerdata/codec_bin_section_1.bin`/`_2.bin`；实际二进制**不在仓库**，由外部工具生成 `:18-22` |
| `firmware/source/functions/calibration.c` | 397 | 14286 | GPL-2.0-or-later | 射频/功率/调制校准表；DMR 使用 `sendQrange` 相关校准（见 `trx.c:311-335`） |

### 2.2 普通 DMR 收/发数据流

```
RX（普通 DMR）:
AT1846S (频率/12.5kHz RF) --I/Q/模拟--> HR-C6000
                                           |
                        [DMR 同步/TDMA/时隙/FEC/CRC/LC/接入]
                                           |
         PORTC_IRQHandler(HR-C6000.c:467)
            |-- SYS 中断 (0x82/0x52/0x51/0x5F)
            |     - 读 CC/CACH (0x52:821-822)
            |     - 读 12B LC (页0x02:838)
            |     - 读 CRC 状态 (0x51:839-840)
            |     - check CC/TS/TG/PC/RXGroup
            |     - 语音帧: 读 27B AMBE (SPI1 页0x03:767)
            |              -> hasEncodedAudio = true (:777)
            |-- TS 中断 (:476) -> 时隙同步/状态机 (:951)
            |-- RX 引脚中断 -> trxActivateRx() (:1279)
            |
      tick_HR_C6000() (:1432)
         - 语音活动: codecDecode(27B, 3) (:1637)
         - soundTickRXBuffer() (:1638)
         - 输出 PCM 到 I2S/SAI 功放
```

```
TX（普通 DMR）:
PTT -> trxEnableTransmission() (trx.c:1438)
        -> trxSetTX()/trxActivateTx()
        -> 语音采样入 wavbuffer
tick_HR_C6000() (:1432)
   DMO: 0x40=0xE3, 0x21=0xA2, 0x22=0x86 (:1463-1466)
        状态 = TX_START_1 (:1484)
   RMO: 状态 = REPEATER_WAKE_1 (:1494)
   编码: 每 2 个 wavbuffer -> codecEncodeBlock() 9B (:1583-1593)
TS 中断 (30ms 节拍, :951)
   TX_START_1: 写 12B LC + 0x50=0x10 + 0x41=0x80 (:1036-1042)
   TX_START_2: 0x41=0x00 (:1045-1047)
   TX_START_3: 再发 LC header (:1050-1053)
   TX_START_4: 0x41=0x00 (:1056-1065)
   TX_START_5: 0x41=0x80 + 0x50=0x10 (:1069-1074)
   TX_1 (inactive): 0x41=0x00 (:1077-1088)
   TX_2 (active): 写 27B AMBE (SPI1 页0x03:1104/1115)
                  0x41=0x80; 0x50=0x08 + (tx_sequence<<4) (:1143-1146)
                  tx_sequence 0..5，随后回 TX_1
   PTT 释放: TX_END_1 写 SILENCE_AUDIO (27B) + 0x50=0x20 (:1154-1162)
              TX_END_2/3 -> 回到 RX 或 IDLE (:1165-1207)
```

### 2.3 状态机、时隙、中断、DMA、SPI

**状态枚举**（`firmware/include/hardware/HR-C6000.h:44-48`）：

```
IDLE
RX_1, RX_2, RX_END
TX_START_1..TX_START_5
TX_1, TX_2, TX_END_1, TX_END_2, TX_END_3_RMO, TX_END_3_DMO
REPEATER_WAKE_1..3, REPEATER_WAKE_FAIL_1..2
```

**关键时隙行为**（`HR-C6000.c:951-1277`）：

- DMR 一个时隙 30 ms；TS 中断每次读取 `0x52` 的 bit2 得到时间码，用“期望翻转 + 连续一致计数”同步时隙（`:954-989`）。`tsLockCount` 最多 5；`rxcnt` 记录不一致，超过 3 次重新同步（`:965-988`）。这是软件对 HR-C6000 时隙的一种“锁定/滤波”。
- DMO（直通）和 RMO（中继）的选择在 `trxSetFrequency()`：`rx==tx` 时为 DMO，否则 RMO（`trx.c:612-632`）。DMO 采用 active timing 并只接收所选时隙；RMO 采用 passive timing，跟随中继时隙（`init_digital_DMR_RX()`、`HRC6000SysReceivedDataInt()`、`:1307-1314`、`:654-662`）。
- RX 启动：收到 CRC 有效、`rpi==0` 的 Voice LC Header，进入 `RX_1` 并设置 `0x41=0x50`（`:717-743`）；迟到入会（POST_ACCESS）在 IDLE 时也直接起 RX（`:600-617`）。
- TX 发送：由 `tick_HR_C6000()` 在 IDLE 且 PTT 有效时启动（`:1455-1495`）；DMO 直接 `TX_START_1`，RMO 先发 repeater wake 帧（`REPEATER_WAKE_1`，12 B `0xB8...`，`:1209-1223`），等待并检测时隙翻转 3 次（`:1232-1239`），失败重试并受 `repeaterWakeUpResponseTimeout`（600 ms）与 `codeplugGetRepeaterWakeAttempts()` 限制（`:1530-1556`）。
- 超时：`int_timeout` 在 200 次 tick 后重新 `init_digital()`（`:1505-1528`）；`tick_cnt` 用于 RX 空闲/超时退出（`:1246-1275`）。
- TX 结束：`TX_END_1` 发 Terminator LC (`0x50=0x20`)；RMO 结束后回到 RX，DMO 结束后回 IDLE（`:1154-1207`）。

**中断/任务关系**：

| 事件 | 入口 | 作用 |
|---|---|---|
| PORTC 系统中断 | `PORTC_IRQHandler()` `HR-C6000.c:467` → `HRC6000SysInterruptHandler()` `:817` | 读 `0x82` 中断标志、`0x52` CC/CACH、`0x51`/`0x5F`；读 LC/CRC；判定 TX/RX/LC；`0x83` 清标志（`:936`） |
| 时隙中断 | `interruptsWasPinTriggered(..., Pin_INT_C6000_TS)` → `HRC6000TimeslotInterruptHandler()` `:951` | 30 ms 节拍：时隙同步、状态机、写 LC/AMBE/切 TX/RX |
| RX 引脚中断 | `HRC6000RxInterruptHandler()` `:1279` | `trxActivateRx()`（AT1846S 切 RX、PA 关） |
| TX 引脚中断 | `HRC6000TxInterruptHandler()` `:1284` | `trxActivateTx()`（AT1846S 切 TX、PA 开、DAC 驱动） |
| 10 ms 任务 | `fw_hrc6000_task()` `:1370`，`timer_hrc6000task=10` `:1376` | 调用 `tick_HR_C6000()` `:1432`，处理慢速状态、超时、AMBE 编码、热点收发 |
| FIFO/音频 | `sound.c:264`/`:316` 的 `I2STransferTransmit/Receive()` | PCM 音频走 I2S/SAI DMA；DMR 的 AMBE/LC 走 SPI，不是 DMA |

**SPI 访问（普通 DMR 的关键事实）**：

| SPI/页 | 用途 | 代码位置 |
|---|---|---|
| SPI0 页 `0x04` CONFIG | DMR 模式、时隙使能、data type、中断、校准、CC 等 | 初始化 `HR-C6000.c:285-333`；DMR 使能 `:1464`；CC `trx.c:1155` |
| SPI0 页 `0x01` | 初始化序列/同步图样 | `HRC6000_init()` `:298-305` |
| SPI0 页 `0x02` | 12 字节 LC（读写） | 读 `:838`；写 `:1122,1407`；wake 帧 `:1212-1216` |
| SPI1 页 `0x03` | 27 字节 AMBE 数据（3×9 B） | 读 `:767`；写 `:1104,1115,1127,1131,1139,1159` |
| SPI0 页 `0x04` 寄存器 | 状态/中断：`0x51`(CRC/data type/sync)、`0x52`(CC/CACH)、`0x5F`(sync type)、`0x82`(中断标志)、`0x83`(清标志)、`0x84/0x86`(子状态) | `:642-652`、`:820-840`、`:936`、`:517` 等 |

> 注意：`SPI1` 访问在 TS/SYS 中断链路中完成（`HR-C6000.c:767,1104`）。移植时必须按照 AetherDX 的并发规则设计：不要在 rtx 线程里长时间阻塞；优先使用硬件中断/短临界区，并把 30 ms 节拍与 OpenRTX 的 `rtx_task` 调度解耦。目标 OpenRTX 的 `HR_Cx000` 公开接口目前没有 DMR 数据/LC/中断 API，需要在 platform 驱动层补 named API，不要在 `radio_UV3x0.cpp` 中直接写裸寄存器。

### 2.4 HR-C6000 初始化与寄存器序列概述

**参考位置**：`firmware/source/hardware/HR-C6000.c:59-197`（常量表）、`:285-333`（初始化流程）；目标驱动已有部分等价实现：`platform/drivers/baseband/HR_C6000_UV3x0.cpp:12-98`（init）、`:126-148`（`dmrMode()`）。目标 `radio_UV3x0.cpp:103-107` 的 DMR 分支里 `C6000.dmrMode()` **被注释**（`:106`）。

初始化层次（不逐字抄寄存器表，只指出顺序和语义）：

1. **上电/唤醒**：`HRC6000_init()` 配置 C6000 SPI 接口，释放 reset、拉低 PWD（`:289-295`）。
2. **PLL/时钟**：写 `0x04` 页的 `0x0A/0x0B/0x0C`（PLL M、分频、时钟源），`:74-77,298`；随后写 `0xB9/0xBA/0xBB` 时钟频率（`:54-56`）。
3. **同步图样和协议参数**：写入 MS sync pattern（6 B，`:59`、`:300`）和 `initSeq2..6`（`:64-72,301-305`）；`0x10=0x6E` 设定 DMR Tier2/Layer2/Repeater/Slot1（`:81`），`0x1F` 低位放 CC（`:84`），`0x22=0x26/0x86` 启动 vocoder（`:87-88`），`0x2E=0x04` 为 DMR TX 提前 400 us（`:98`），`0x5F=0xF0` 使能 MS/BS/TDMA 同步检测（`:111`），`0x81=0xFF` 开中断（`:112`）。
4. **CODEC/音频/射频前端**：`0xE0`, `0xE2..0xE5`, `0xC2`, `0xE3`, `0xE4` 等（`:129-135`）；`0x40=0xC3` 使能 DMR TX/RX + passive timing（`:138`）；`0x41=0x40` 设定下一时隙接收（`:139`）。
5. **POST 初始化**：`spiInitReg0x04_PostInitBlock1`（`:143-152`）清除/复位、关闭 DMR TX/RX，再 `PostInitBlock2`（`:154-197`）重新设置寄存器、`0x40=0xC3`、`0x41=0x40`、`0x10=0x6E`、`0x00=0x3F` 复位 DMR 协议/物理层。
6. **DMR 模式切换**：目标驱动中的 `HR_Cx000::dmrMode()`（`HR_C6000_UV3x0.cpp:126-148`）写 `0x10=0x4F`（DMR Tier I/TimeSlot/2nd layer/relay/aligned）、`0x81=0x19`、`0x01=0xF0`、`0x1F=0x10`（CC）、`0x41=0x40`、`0x5F=0xC0` 等；这部分来自参考实现/原厂序列，**必须逐项核对硬件手册/来源**。目标 `radio_UV3x0.cpp` 当前没有调用它。
7. **CC 设置**：`trxSetDMRColourCode()` 写 `0x04 页 0x1F` 的高 4 位（`trx.c:1153-1157`）；目标驱动可以暴露 `setColourCode()`，不要让应用层直接写寄存器。
8. **校准**：`trxUpdateC6000Calibration()` 写 `0x37` DAC 移位、`0x04` Q 偏置、`0x46` 相位/幅度、`0x47/0x48` 双点调制（`trx.c:1026-1055`）；目标 UV380 已有 `setModOffset`/`setModAmplitude`/`setInputGain` 等接口，但需验证 DMR 路径是否使用正确的校准表。

> 参考价值与风险：HR-C6000 初始化/寄存器表在 OpenGD77 中大量来自 GD-77 官方固件的逆向（注释明说 “GD-77 FW V3.1.1 data from ...”），不是芯片手册逐项推导。**不要复制这些序列**；如果要移植，必须用 HR-C6000 数据手册/外部文档核对，并遵守 OpenRTX 的“每个硬件值注明来源”规范（AGENTS.md 的 Hardware Targets 规则）。目标已有 `HR_C6000_UV3x0.cpp:126-148` 的实现，其来源也需要独立审计。

### 2.5 呼叫/联系人/组呼/个呼、时隙/色码、嵌入数据

**频道/联系人数据模型**（`codeplug.h`）：

- 频道：`rxColor`/`txColor`（`:132-134`）、`rxGroupList`（`:133`）、`contact`（`:136`）、`flag2`（`:138`，TS 位 `0x40`，`trx.c:1203`）等。
- 联系人：`tgNumber`、`callType`（TG/PC/ALL，`codeplug.h:158-160`）、`reserve1` 的 TS override 位（`bit0` 表示有无 override，`bit1` 覆盖 TS，`:162`）。
- RX Group：最多 32 个 TG 指针（`:150-152`），`codeplugRxGroupGetDataForIndex()` 把联系人索引解析成 TG 数组（`codeplug.c:595-633`）。
- 本机 DMR ID：存储在 EEPROM `0x00E8`（`codeplug.c:51`），`codeplugGetUserDMRID()` `:1104`。

**运行时呼叫判定**（`HR-C6000.c`）：

- 从 LC 提取 `TG_CALL_FLAG`/`PC_CALL_FLAG` + DST/SRC（`:842-851`）。
- `checkTalkGroupFilter()`（`:374-410`）按 `nonVolatileSettings.dmrDestinationFilter` 分支：NONE（全部）、TG（目的 TG 匹配 `trxTalkGroupOrPcId`）、DC（接收方是联系人中的 PC）、RXG（当前 RX Group 的 TG 列表）。PC 还可由 `privateCalls` 设置控制（`:376-379`）。
- `checkColourCodeFilter()`（`:412-415`）要求收到 CC == 当前设置 CC；CC 可从接收信号学习，`ccHold` 在接收音频期间保持（`:825-835`）。
- `checkTimeSlotFilter()`（`:340-372`）处理 DMO/RMO 和 TS 过滤；未开启 TS 过滤时，锁定时隙后按 `dmrCaptureTimeout` 保持（`:344-368`）。
- `callAcceptFilter()`（`:1410-1428`）决定私有呼叫/组呼是否被接受；热点模式接受所有 TG/PC，普通模式只接受组呼或发给本机的 PC。
- LastHeard：LC 变化后写入 12 B 到 `DMR_frame_buffer`（`:842-873`）；`uiUtilities.c:557` 起更新一条 LastHeard 记录（ID/TG/TS/TA/时间）。Talker Alias 通过 LC 的 `FLCO_TALKER_ALIAS_*` 块拼装（`HR-C6000.c:417-465`、`uiUtilities.c:697-757`）；DMR GPS 嵌入数据由 `decodeGPSPosition()` 解析（`uiUtilities.c:773`）。
- 个呼：`uiPrivateCall.c:27-68` 弹出 Yes/No；接受后 `acceptPrivateCall()` 设置私呼目标/时隙（`uiUtilities.c:2204`）。组呼/私呼切换由频道 `contact`、RX Group 与 `overrideTG` 决定（`uiChannelMode.c:482-506`）。
- 扫描：DMR 扫描通过 `loadChannelData()`/`scanApplyNextChannel()` 切换频道，并对 DMR 设置最小驻留时间 `SCAN_DMR_SIMPLEX_MIN_INTERVAL`（`uiChannelMode.c:391-421`）；`scanStart()` `:1837`。数字静噪/信号检测：`trxCheckDigitalSquelch()`（`trx.c:447-479`，基于 RSSI/noise 阈值），真正的语音门控由 LC/CRC/CC/TS/TG 过滤和 `hasEncodedAudio` 决定。
- 语音提示：AMBE 数据从外部 Flash 地址 `0xE0000` 开始，TOC 256 项，数据按 27 字节 AMBE 帧存放（`voicePrompts.c:25-47`）；`voicePromptsTick()` 调 `codecDecode(...,3)`（`:97`）；`tick_HR_C6000()` 接收时优先播语音提示（`HR-C6000.c:1633-1639`）。这些 AMBE 数据**不在源码仓库，且不可假定可再分发**。

**短信/嵌入数据**：

- 当前快照没有 DMR SMS/文本消息协议实现（仅 `MESSAGEBOX` UI 用于提示/确认、联系人/私呼，不是 DMR 文本消息）。
- 已有的“嵌入数据”是 DMR LC 中的 Talker Alias/GPS 以及热点路径的 `DMREmbeddedData`（4 块嵌入 LC/5-bit CRC/Hamming(16,11)）和 MMDVM `QSO_INFO` 显示信息。
- 如果 AetherDX 需要 DMR 文本短信，应按 ETSI TS 102 361 的 Short Data/UDT 或厂商实现另行设计，不能从本快照“抽取”。

### 2.6 普通 DMR 的 MCU/HR-C6000 分工总表

| 功能 | 谁做 | 依据 |
|---|---|---|
| DMR 同步/时隙/TDMA | HR-C6000 | 配置 `0x10`/`0x40`/`0x41`；时隙中断只做寄存器推进 |
| DMR 语音帧 CRC/FEC/交织 | HR-C6000 | MCU 普通 DMR 路径无 BPTC/Hamming/RS129 调用；MCU 只取 27 B AMBE/12 B LC |
| DMR LC 的编解码 | HR-C6000（MCU 通过页 0x02 读写 12 B） | `HR-C6000.c:838,1122,1407` |
| DMR 色码/时隙/目标过滤 | MCU 软件 | `checkColourCodeFilter`/`checkTalkSlotFilter`/`checkTalkGroupFilter` |
| AMBE 编解码 | MCU 的专有提取二进制 | `codec.c` + 固定地址；`codec_bin.S` |
| 频率合成/模拟前端 | AT1846S（MCU I2C 控制） | `trx.c:593-703`, `trxUpdateAT1846SCalibration()` |
| PA/功率/调制偏置 | MCU GPIO/DAC + HR-C6000 校准值 | `trx.c:762-925,1026-1055`；`radio_UV3x0.cpp` 目标实现 |
| 呼叫显示/联系人/LastHeard | MCU | `uiUtilities.c`、`uiChannelMode.c`、`codeplug.c` |
| 语音提示 | MCU + 外部 Flash AMBE 数据 | `voicePrompts.c` |

---

## 3. 热点 DMR 详细分析

### 3.1 文件清单

| 路径 | 行数 | 字节 | 许可证头 | 职责 / 关键 API 与行号 | 依赖 |
|---|---:|---:|---|---|---|
| `firmware/source/hotspot/dmrDefines.c` | 120 | 5396 | GPL-2.0-or-later（OpenGD77/MMDVM 风格） | DMR 常量：帧长度、同步字、Data Type、DPF、FID、FLCO 枚举（`dmrDefines.h:27-134`）；实现定义见 `:20-120` | 无（仅头文件） |
| `firmware/source/hotspot/dmrUtils.c` | 83 | 2407 | **GPL-2.0-only**（源文件头，`dmrUtils.c:6-13`） | 字节/位 BE/LE 转换、`dmrUtils_compare()`（`:19-83`） | 无；**不可直接并入 GPLv3** |
| `firmware/source/hotspot/BPTC19696.c` | 391 | 12345 | GPL-2.0-or-later（Ian Wraith/Jonathan Naylor，MMDVM） | BPTC(196,96) 编解码：`BPTC19696_init()` `:56`；`decode()` `:63`；`encode()` `:79`；交织/反交织、Hamming 行/列检查 `:133-354` | `dmrUtils`、`Hamming` |
| `firmware/source/hotspot/Hamming.c` | 329 | 10835 | GPL-2.0-or-later（G4KLX） | Hamming(15,11)/(13,9)/(10,6)/(16,11)/(17,12) 编解码；函数见 `:24-322` | 无 |
| `firmware/source/hotspot/RS129.c` | 127 | 7748 | GPL-2.0-or-later（G4KLX） | RS(12,9) 校验：`RS129_encode()` `:100`（msg 9 B → parity 3 B）；`RS129_check()` `:121`（check 12 B） | 无 |
| `firmware/source/hotspot/DMRLC.c` | 148 | 3901 | GPL-2.0-or-later（G4KLX） | LC 结构 `DMRLC_T`（`DMRLC.h:26-36`）+ 结构与字节/位转换：`DMRLC3()` `:25`、`DMRLCfromBytes()` `:36`、`DMRLCfromBits()` `:59`、`DMRLC_getDataFromBytes()` `:108`、`DMRLC_getDataFromBits()` `:134` | `dmrDefines`、`dmrUtils` |
| `firmware/source/hotspot/DMRFullLC.c` | 94 | 2636 | GPL-2.0-or-later（Ian Wraith/G4KLX） | Full LC：`DMRFullLC_decode()` `:28` = BPTC 解 + CRC mask + RS129；`DMRFullLC_encode()` `:63` = RS129 + CRC mask + BPTC；支持 Voice LC Header/Terminator | `BPTC19696`、`RS129`、`dmrDefines`、`dmrUtils`、`DMRLC` |
| `firmware/source/hotspot/DMRShortLC.c` | 217 | 7179 | GPL-2.0-or-later（G4KLX） | Short LC 编解码：`DMRShortLC_decode()` `:43`；`DMRShortLC_encode()` `:63`；内部 Hamming(17,12) 行/列 `:78-216` | `dmrDefines`、`DMRLC`、`dmrUtils`、`Hamming`、`BPTC19696`（包含，但主路径用 Hamming） |
| `firmware/source/hotspot/DMRSlotType.c` | 289 | 27197 | GPL-2.0-or-later（G4KLX/MMDVM_HS） | Slot Type（CC + data type）编解码：`DMRSlotType_decode()` `:256`、`DMRSlotType_encode()` `:274`；内部 syndrome/Hamming 逻辑 `:226-253` | `dmrDefines`（源码只包含 `DMRSlotType.h`，自带编码表） |
| `firmware/source/hotspot/DMREmbeddedData.c` | 341 | 9533 | GPL-2.0-or-later（G4KLX） | 嵌入 LC 4 块累积/解码/编码：`initEmbeddedDataBuffers()` `:43`、`addData()` `:52`、`setLC()` `:120`、`getData()` `:178`、`getLC()` `:291`、`getFLCO()` `:312`、`getRawData()` `:323`；内部 Hamming(16,11) `:160-162,239-242` 和 5-bit CRC `:133,280` | `dmrUtils`、`Hashing`、`CRC`、`DMRLC`、`dmrDefines` |
| `firmware/source/hotspot/CRC.c` | 239 | 9498 | GPL-2.0-or-later（G4KLX） | 5-bit CRC、CCITT-16(162/161)、CRC8：`CRC_checkFiveBit()` `:121`、`CRC_encodeFiveBit()` `:129`、`CRC_addCCITT162()` `:145`、`CRC_checkCCITT162()` `:166`、`CRC_addCCITT161()` `:186`、`CRC_checkCCITT161()` `:208`、`CRC_crc8()` `:229` | 无 |
| `firmware/source/hotspot/QR1676.c` | 117 | 6267 | GPL-2.0-or-later（G4KLX） | QR(16,7,6) 编解码：`CQR1676_encode()` `:95`、`CQR1676_decode()` `:106`；用于 EMB 字节保护 | 无 |
| `firmware/source/hotspot/uiHotspot.c` | 2504 | 65339 | GPL-2.0-or-later（OpenGD77） | MMDVM 串口桥：帧命令 `:81-136`；`hotspotStateMachine()` `:1434`；`handleHotspotRequest()` `:2247`；`hotspotModeReceiveNetFrame()` `:1201`；`hotspotSendVoiceFrame()` `:901`；`sendVoiceHeaderLC_Frame()` `:937`；`sendTerminator_LC_Frame()` `:974`；`getEmbeddedData()` `:1014`；`storeNetFrame()` `:1154`；`hotspotRxFrameHandler()` `:1005`；`handleDMRShortLC()` `:2009`（空实现）；`setQSOInfo()` `:2024` | `BPTC19696`、`DMRFullLC`、`DMRShortLC`、`DMRSlotType`、`DMREmbeddedData`、`QR1676`、`usb_com`、`sound` |
| `firmware/include/hotspot/*.h` | 27-136 | 1032-5494 | 大多 GPL-2.0-or-later；`dmrUtils.h` 写 or-later（与 `.c` 不一致） | 上述模块 API/常量 | — |

> `DMRSlotType` 在当前 `uiHotspot.c` 中只有被注释的调用（`:1216`），`DMRShortLC` 的 `handleDMRShortLC()` 为空（`:2009-2021`）；`DMRShortLC`/`DMRSlotType` 的实现存在，但还不是当前热点收发的必经路径。`BPTC19696`/`Hamming`/`RS129`/`DMRFullLC`/`DMREmbeddedData`/`CRC`/`QR1676` 是实际使用的核心。

### 3.2 热点帧接口与调用链

**MMDVM 串口帧**：

- 帧起始字节 `0xE0`（`uiHotspot.c:81`），第 2 字节是长度，第 3 字节是命令。
- 主要命令：`GET_VERSION 0x00`、`GET_STATUS 0x01`、`SET_CONFIG 0x02`、`SET_MODE 0x03`、`SET_FREQ 0x04`、`DMR_DATA1 0x18`、`DMR_DATA2 0x1A`、`DMR_SHORTLC 0x1C`、`DMR_START 0x1D`、`DMR_ABORT 0x1E`、`QSO_INFO 0x91` 等（`:83-128`）。
- USB CDC 收到数据后，`virtual_com.c:189` 把数据复制到 `com_requestbuffer` 并置 `com_request=1`；`uiHotspot.c:465-471` 在菜单心跳中调用 `processUSBDataQueue()`，再 `handleHotspotRequest()`。
- `handleHotspotRequest()` 的分派（`:2247-2450`）：`SET_CONFIG/SET_MODE/SET_FREQ` 进入配置路径；`DMR_DATA2` 进入 `hotspotModeReceiveNetFrame()`；`DMR_DATA1` 单工热点直接 NAK（`:2343-2346`）；`DMR_SHORTLC` 调用空的 `handleDMRShortLC()`；`QSO_INFO` 调用 `setQSOInfo()`。

**网络 → RF（Host 发语音）的转换链**：

```
USB CDC DMR_DATA2 frame (33 B air frame + 4 B MMDVM header + 2 B RSSI)
  -> handleHotspotRequest() (:2247)
  -> hotspotModeReceiveNetFrame() (:1201)
       DMRFullLC_decode(buf+4, DT_VOICE_LC_HEADER, &lc) (:1215)
            = BPTC19696_decode -> CRC mask -> RS129_check -> DMRLCfromBytes
       if src/dst valid: update trxTalkGroupOrPcId/trxDMRID/hotspotTxLC; state buffering
       else: storeNetFrame() (:1154)
              getEmbeddedData() (:1014)
                CQR1676_decode(EMB)
                DMREmbeddedData_addData(audio, lcss)
                DMREmbeddedData_getRawData() -> hotspotTxLC
              copy audio payload to wavbuffer
  -> hotspotStateMachine() 进入 TRANSMITTING (:1671)
  -> trxEnableTransmission()
  -> HR-C6000 TS 中断 TX_2 时:
       SPI1 写 27 B AMBE (:1127)
       SPI0 写 12 B LC (页0x02 :1122)
```

**RF → 网络（Host 收语音）的转换链**：

```
HR-C6000 RX voice frame
  -> DMR_frame_buffer[12..38] = 27 B AMBE, + HOTSPOT_RX_* 命令
  -> tick_HR_C6000() (:1601-1607) hotspotRxFrameHandler(DMR_frame_buffer)
  -> hotspotStateMachine() (:1541-1569)
       HOTSPOT_RX_START/LATE -> sendVoiceHeaderLC_Frame() (:937)
             -> DMRFullLC_encode(..., DT_VOICE_LC_HEADER) (:955)
             -> DMREmbeddedData_setLC() (:962)
       HOTSPOT_RX_AUDIO_FRAME -> hotspotSendVoiceFrame() (:901)
             -> DMREmbeddedData_getData(embData, seq) (:923)
             -> 重排 27 B 音频、同步字、EMB，加 RSSI
       HOTSPOT_RX_STOP -> sendTerminator_LC_Frame() (:974)
             -> DMRFullLC_encode(..., DT_TERMINATOR_WITH_LC) (:989)
  -> enqueueUSBData() (:820) -> CDC 发送
```

**FEC/LC 的配合方式（模块级）**：

- **Full LC**：`DMRFullLC_encode()` 先 `DMRLC_getDataFromBytes()` 得到 12 B；`RS129_encode(lcData, 9, parity)` 生成 3 B parity；按 data type 异或 `VOICE_LC_HEADER_CRC_MASK` 或 `TERMINATOR_WITH_LC_CRC_MASK` 放入 `lcData[9..11]`；`BPTC19696_encode()` 生成 33 B 空中块（`DMRFullLC.c:63-94`）。解码反向：`BPTC19696_decode()` → 去 CRC mask → `RS129_check()` → `DMRLCfromBytes()`（`:28-61`）。
- **BPTC**：`BPTC19696_decode()` 把 196 位拆出，按 `(a*181) mod 196` 反交织，15 列用 Hamming(13,9)，9 行用 Hamming(15,11)，提取 96 位（`BPTC19696.c:63-256`）；编码反向（`:79-391`）。
- **Short LC**：`DMRShortLC_decode/encode()` 对 9 B 短 LC 以 Hamming(17,12) 编解码（`DMRShortLC.c:43-216`）；当前热点命令处理未实现。
- **嵌入 LC/EMB**：`CQR1676_decode()` 解 2 B EMB；`DMREmbeddedData_addData()` 按 LCSS 把 4 块中的 72 位累积；内部 Hamming(16,11)+5-bit CRC 校验；`DMREmbeddedData_getRawData()` 输出 9 B LC 数据。编码时 `DMREmbeddedData_setLC()` 把 DMRLC 写入 72 位并 `CRC_encodeFiveBit()`/Hamming 编码，`DMREmbeddedData_getData()` 取每块 EMB（`DMREmbeddedData.c:120-178,224-341`）。
- **Slot Type**：`DMRSlotType_decode/encode()` 把 8 位 slot type 中的 CC/data type 编解码（`DMRSlotType.c:256/274`）；当前未启用。

### 3.3 与普通 DMR 是否复用

- **代码层面不共用**：普通 DMR 的 `trx.c`/`HR-C6000.c` 不调用 `BPTC19696`、`Hamming`、`RS129`、`DMRFullLC`、`DMRShortLC`、`DMRSlotType`、`DMREmbeddedData`、`CRC`、`QR1676`（全仓库检索：这些函数只在 `hotspot/` 内部被调用，或只在注释中出现）。
- **共享的只有数据定义**：`HR-C6000.c:21` `#include "hotspot/dmrDefines.h"`，用于 `FLCO_*`、`DT_*`、`DMR_*` 等常量（例如 TA/GPS/FLCO 检查 `:842`、`:417-465`）。没有复用热点 FEC 实现。
- **结论**：热点模块适合作为**协议/FEC 库**抽取到 AetherDX 的 `openrtx/src/protocols/DMR/`，用于单元测试、MMDVM 兼容、数据/LC 解析、未来软件调制解调；但普通 DMR 在 HR-C6000 方案下不需要这些模块完成空口 FEC 编解码。不要把普通 DMR 的“已经跑通”与热点 FEC 的“已经跑通”混在一起验收。

---

## 4. 可提取 / 需重写 / 受限清单

### 4.1 许可证逐项判定

| 文件/组件 | 许可证/来源 | 与 AetherDX GPL-3.0-or-later 的关系 | 建议 |
|---|---|---|---|
| `firmware/source/hotspot/BPTC19696.c`、`Hamming.c`、`RS129.c`、`DMRLC.c`、`DMRFullLC.c`、`DMRShortLC.c`、`DMREmbeddedData.c`、`CRC.c`、`QR1676.c`、`dmrDefines.c`、`DMRSlotType.c` | GPL-2.0-or-later；多数来自 Ian Wraith/G4KLX/MMDVM/MMDVM_HS，OpenGD77 仅做了移植/合并 | **兼容**（GPLv2-or-later 可按 GPLv3 使用），但必须保留原作者版权与许可证通知 | 可提取算法实现并保留 GPL-2.0-or-later 头；**最保守**是改用 MMDVM/MMDVM_HS 上游同源文件或按 ETSI TS 102 361 重写；不要复制 OpenGD77 README 的附加限制 |
| `firmware/source/hotspot/dmrUtils.c` | 源文件头 **GPL-2.0-only**（`dmrUtils.c:6-13`；`dmrUtils.h` 却是 or-later） | **不兼容**：GPLv2-only 不能并入 GPLv3 项目 | **必须重写**（bit/byte 转换、compare 等 83 行小工具，按规范重写成本极低） |
| `firmware/source/dmr_codec/codec_bin.S` + `linkerdata/codec_bin_section_1/2.bin` | 源文件是 GPL-2.0-or-later，但实际二进制来自原厂固件、仓库不带、生成器从失效地址下载 | **不是 GPL 开源代码**，来源不明/非自由 | **禁止复制/链接**；AetherDX 不得引入该二进制或提取物 |
| `firmware/source/dmr_codec/codec.c`、`codec.h` | GPL-2.0-or-later，但接口硬编码 `AMBE_DECODE/ENCODE` 固定地址，依赖上述二进制 | 头文件虽然自由，但实现不可用 | 只可参考接口/调用约定，不能照搬固定地址调用；需自研 codec 抽象 |
| `firmware/source/dmr_codec/mbelib.c`、`mbelib.h` | GPL-2.0-or-later（mbelib Author） | 源码兼容；但只做 ECC/解包，不解决 AMBE 声码器合成/编码；AMBE 算法本身可能有专利/许可问题 | 不用于充数；若采用，单独做法律评估，且不把它当作 AetherDX 的 DMR 语音方案 |
| `firmware/source/functions/voicePrompts.c` 的 AMBE 数据 | 代码 GPL-2.0-or-later；AMBE 提示数据在外部 Flash、非仓库、非自由 | 数据不能复制 | 只借鉴“提示序列/缓存”思路；数据改用 AetherDX 自有语音提示方案 |
| `firmware/source/hardware/HR-C6000.c`、`trx.c`、`codeplug.c`、`settings.c`、`ui*.c` 等 | 多数 GPL-2.0-or-later；但含大量 GD-77/DM-1801 板级引脚、原厂固件逆向寄存器值、单色 LCD UI | 许可证逐文件可能兼容；但 README 的 “amateur/educational only / commercial forbidden” 是冲突的附加文字，且原厂逆向数据来源不清 | **不直接复制**；把它当参考实现/时序说明，按 AetherDX 架构重写；硬件寄存器值须另查手册并注明来源 |
| `README.md`、`firmware/readme.md`、`firmware/linkerdata/disclaimer.txt` | README 声明 GPLv2 + “仅限业余/教育、禁止商业”；disclaimer 是 BSD 风格文本 | 附加限制与 GPL 冲突；不能把仓库整体当作标准 GPL 来源 | 不复制其文本/代码；AetherDX 保持 GPL-3.0-or-later + SPDX，不加附加限制 |
| 热点代码上游（MMDVM/MMDVM_HS） | 同样 GPL-2.0-or-later（Ian Wraith/G4KLX 等） | 兼容 | 推荐优先从上游获取，保留 copyright/permission notice；不要在 OpenGD77 的 “Ported to OpenGD77” 修改版上叠加来源不明修改 |

> 说明：根 `LICENCE` 是 GPL v2 文本，而很多源文件头写 “version 2 or any later version”；本文按**源文件头的逐文件声明**做兼容性判断，但最终发布前应由项目维护者做逐文件许可审查，本文不是法律意见。

### 4.2 可提取到 `openrtx/src/protocols/DMR/` 的建议文件清单

> 当前工作区已存在未跟踪的 C 风格 DMR 文件（`openrtx/src/protocols/DMR/BPTC19696.c` 等）；分析当时未接入构建，后续可能已有并行任务将其注册。以下为架构建议；无论采用 C 还是 C++，都必须去掉 OpenGD77 的 `.data.$RAM2` 链接段属性、全局静态缓冲和未使用/被注释代码。

| 建议目标文件 | 来源/推荐 | 职责 | 备注 |
|---|---|---|---|
| `protocols/DMR/BPTC19696.{h,c}` 或 `Bptc19696.{hpp,cpp}` | 热点 `BPTC19696.c`（GPL-2.0-or-later）或 ETSI 重写 | BPTC(196,96) 编码/解码、交织/反交织、Hamming 行/列 | 用调用方提供缓冲，避免静态 196 位数组；提供失败/纠错计数 |
| `protocols/DMR/Hamming.{h,c}` 或 `Hamming.{hpp,cpp}` | 热点 `Hamming.c` | (15,11)/(13,9)/(10,6)/(16,11)/(17,12) | 纯函数；可先做表驱动/逐位实现并测试 |
| `protocols/DMR/RS129.{h,c}` 或 `Rs129.{hpp,cpp}` | 热点 `RS129.c` | RS(12,9) 校验生成/检查 | 保留原版权头；测试已知码字 |
| `protocols/DMR/DMRCRC.{h,c}` 或 `DmrCrc.{hpp,cpp}` | 热点 `CRC.c` | 5-bit CRC、CCITT-16(162/161)、CRC8 | 不要与 `core/crc.h` 重复造轮子；若已有通用 CRC 则复用上层 |
| `protocols/DMR/QR1676.{h,c}` 或 `Qr1676.{hpp,cpp}` | 热点 `QR1676.c` | QR(16,7,6) 编解码 | 用于 EMB 保护 |
| `protocols/DMR/DMRLC.{h,c}` 或 `DmrLc.{hpp,cpp}` | 热点 `DMRLC.c` | LC 结构：PF/R/FLCO/FID/options/srcId/dstId/rawData[12] 与字节/位转换 | 结构字段命名/类型按 AetherDX 规则；避免 `typedef struct` 新增 |
| `protocols/DMR/DMRFullLC.{h,c}` 或 `DmrFullLc.{hpp,cpp}` | 热点 `DMRFullLC.c` | Full LC（Voice LC Header/Terminator）编码/解码 | 依赖 BPTC、RS129、CRC mask、DMRLC |
| `protocols/DMR/DMRShortLC.{h,c}` 或 `DmrShortLc.{hpp,cpp}` | 热点 `DMRShortLC.c` | Short LC 编解码 | 普通 DMR 阶段可暂不启用；与 `DMRLC`/Hamming 配套 |
| `protocols/DMR/DMREmbeddedData.{h,c}` 或 `DmrEmbeddedData.{hpp,cpp}` | 热点 `DMREmbeddedData.c` | 4 块嵌入 LC、5-bit CRC、Hamming(16,11)、LC 提取 | 注意 `uiHotspot` 的 LCSS 语义；用显式状态对象替代全局变量 |
| `protocols/DMR/DMRSlotType.{h,c}` 或 `DmrSlotType.{hpp,cpp}` | 热点 `DMRSlotType.c` | slot type/CC/data type 编解码 | 当前热点未启用，但普通 DMR/软件帧解析会用到 |
| `protocols/DMR/dmrDefines.{h,c}` 或 `DmrConstants.hpp` | 热点 `dmrDefines.c`（GPL-2.0-or-later）或按 ETSI 重写 | 帧长度、同步字、data type、DPF/FID/FLCO、CRC mask 常量 | 建议改为常量数组/`constexpr`，不暴露可变全局 `extern const unsigned int`；若从 OpenGD77 复制须保留许可 |
| `protocols/DMR/DMRUtils.{h,c}` 或 `DmrUtils.{hpp,cpp}` | **重写** | 位/字节 BE/LE 转换、比较 | 不复制 `dmrUtils.c`（GPL-2.0-only）；可复用 `protocols/M17/Utils.hpp` 的 `getBit/setBit` 思路 |
| `protocols/DMR/DMRFraming.{h,c}`（后续） | 新设计 | 33 B 空中帧 ↔ LC/AMBE/EMB 组合，同步字/数据 type，序列号 | 普通 DMR 的 C6000 路径未必需要；为未来软件调制解调/测试保留 |
| `protocols/DMR/DMRVoiceCodec.{h,c}`（后续） | 新设计 | `encode/decode(9B/27B)` 抽象、可选外部实现 | 只是接口；具体 AMBE 实现另案，受许可证/专利约束 |

> `dmrDefines.h` 中 `dmrDefines.c` 的很多 `extern const` 可以整理为 `static constexpr`/`const` 数组；不要沿用 OpenGD77 的 `#include "hotspot/..."` 路径。AetherDX 协议头建议放在 `openrtx/include/protocols/DMR/`，实现放 `openrtx/src/protocols/DMR/`，并在 `meson.build` 的 `openrtx_src` 中注册（分析时 `openrtx_src` 只有 M17/APRS；若并行任务已加入 DMR，则以实际文件为准）。
>
> 命名：若严格遵循 M17 风格，采用“一文件一 class、PascalCase 类名、`.hpp/.cpp`”；若沿用并行工作已开始的 C 风格，则保持模块前缀函数（如 `dmr_bptc19696_encode`）并保证无全局可变状态。**不要**把 OpenGD77 的 `bool` 数组、`unsigned char`、`__attribute__((section(...)))` 原样带入。

---

## 5. 与 AetherDX 的差距

### 5.1 RTX / OpMode

- `openrtx/include/rtx/rtx.h:69-74` 有 `OPMODE_DMR = 2`，但 `rtxStatus_t` 没有 DMR 专用字段（只有 M17 字段，`:44-55`）。
- `openrtx/src/rtx/rtx.cpp:143-157` 的模式 switch 只有 `OPMODE_NONE`、`OPMODE_FM`，`OPMODE_M17` 在 `#ifdef CONFIG_M17` 下；**没有 `OPMODE_DMR`**，会落到 `default: currMode = &noMode`。没有 `OpMode_DMR` 类/文件。
- `OpMode` 接口（`openrtx/include/rtx/OpMode.hpp`）要求 `enable/disable/update/getID/rxSquelchOpen/addPacketRx/addPacketTx`；DMR 模式需要实现这些（至少前四项）。
- rtx FSM 约束：AGENTS.md 要求 “enter-do-one-thing-exit”、不要阻塞 loop。DMR 30 ms 时隙不能靠 `sleepFor` 或长循环；应使用硬件 TS 中断 + 每 tick 非阻塞处理，或把时隙推进放到 platform 驱动/中断中。rtx 线程可能被 M17/UI/RTX 配置共享，设计时要验证优先级与抖动。
- `rtxStatus_t` 是 `memcpy` 整体复制的结构（`rtx.cpp:106`）；如果加入 DMR 字段，需确认所有初始化/清零路径、序列化/UI 使用都安全；不要把 DMR 业务字段塞进通用 `pktDesc`（AGENTS.md）。

### 5.2 硬件驱动/平台

- `platform/drivers/baseband/radio_UV3x0.cpp:93-124`：
  - `OPMODE_DMR` 只设置 `at1846s.setOpMode(DMR)`、`setBandwidth(12.5)`，**`C6000.dmrMode()` 被注释**（`:106`）。
  - `radio_enableTx()`（`:205-230`）只处理 FM/M17，DMR 无 TX 启动（`C6000.startAnalogTx` 不适用于数字 DMR）。
  - `radio_enableRx()` 是通用 AT1846S 配置，DMR 可复用一部分，但需要 C6000 TX/RX 时序、PA、AF 路径配合。
  - `radio_updateConfiguration()`（`:291-363`）根据频率选择 `analogSendQrange`/`sendQrange`，DMR 已考虑校准表选择（`:311-313`），但整体未验证。
- `platform/drivers/baseband/HR_C6000_UV3x0.cpp:126-148` **已有 `dmrMode()`**，但：
  - 目标 `HR_C6000.h`/`HR_Cx000.h` 没有 DMR 数据页读写、LC 读写、TS/IRQ 状态 API；当前 `HR_C6000_UV3x0.cpp` 也没有 DMR 中断处理。
  - `HR_C6000_CS7000.cpp:149-152` 的 `dmrMode()` 是空实现，`HR_C6000_GDx.cpp` 的 `dmrMode`/`fmMode` 也是空（`:141-143`）；不要假设所有 HR-C6000 目标可直接开 DMR。
  - `dmrMode()` 中寄存器值/初始化序列缺少手册来源注释（AGENTS.md 要求 hardware value 注明来源）。需要与 HR-C6000 datasheet/外部文档核对，且核查该实现是否来自 OpenGD77/原厂逆向，避免把受限内容带入。
  - 需要新增 named API（示例，非最终命名）：`setDmrMode()`、`setColourCode()`、`readLc()`/`writeLc()`、`readAmbe()`/`writeAmbe()`、`enableDmrTx/Rx()`、`getDmrStatus()`、中断回调/清除；不要暴露原始 SPI 页寄存器给 `radio_UV3x0.cpp`。
- `AT1846S_UV3x0.cpp:146` 已处理 `DMR` opmode；`radio_UV3x0` 使用它，但需在 UV380 实机上确认 12.5 kHz、频偏、PA 时序。
- 目标 `AT1846S_UV3x0.cpp`/`HR_C6000_UV3x0.cpp` 是否已有 DMR 数据页支持需在实现时逐个查；目前 `HR_C6000` 类只有 CTCSS/tone API，不能完成 DMR 语音/LC 数据搬运。

### 5.3 Codec / 音频

- AetherDX 现有语音 codec 是 **Codec2 3200**（`openrtx/src/core/audio_codec.c:211,301`，`meson.build:131-150`），用于 M17/实验；**不是 AMBE+2**。DMR 需要 AMBE+2（或硬件实现）的 9 B/27 B 帧格式。
- OpenRTX 的音频路径（`audioPath`、`codec_startEncode/Decode`、I2S DMA）是现成的，但 DMR 帧 27 B/时隙和 20 ms 声码器帧的节拍与 M17 不同；需要专门的 `DmrCodec` 抽象/缓冲设计，不能直接把 M17 的 `codec_popFrame`/`codec_pushFrame` 当作 AMBE。
- **合法 AMBE 实现目前不存在于 AetherDX**。可探索的路线（需法务/硬件验证）：(a) 取得 AMBE+2 合法 SDK/硬件；(b) 使用 HR-C6000 内部与 AMBE 相关的能力（若有公开/授权方式，且不是提取官方固件）；(c) 外部声码器模块；(d) 无语音阶段。不要引入 OpenGD77 的 `codec_bin`、提取固件段或来源不明的 AMBE 库。

### 5.4 CPS / 设置 / UI / 语音提示

- CPS 模型已有 DMR 结构：
  - `dmrInfo_t`（`rxColorCode/txColorCode`、`dmr_timeslot`、`contact_index`，`openrtx/include/core/cps.h:113-121`）；
  - `dmrContact_t`（`id`、`contactType`，`:136-144`）；
  - `channel_t` 含 `dmr` union（`:246-251`）；contact 含 `dmr`（`:263-277`）。
  - 但 `cps_getDefaultChannel()`（`openrtx/src/core/cps.c:17-...`）只设置 FM/M17；没有 DMR 默认/校验逻辑；CPS 解析是否支持 DMR 字段需单独检查（当前构建/UI 未接入）。
- `struct settings`（`openrtx/include/core/settings.h:95-120`）没有 DMR ID、DMR 过滤、TA、热点、CC/TS 等字段；若加入，必须按 AGENTS.md **追加到末尾**，并保持 A/B 分区兼容与版本迁移策略。UI 语言表 `stringsTable_t` 追加也需全语言同步。
- UI：
  - `openrtx/src/ui/default/ui_main.c:135-138,345` 只有 `DMR TG%s` 的主屏占位；`ui_menu.c:1027-1028` 的 DMR RX/TX 收件箱是保留页；`ui.c:1178-1181` 的 FM↔M17 切换没有 DMR。
  - 需要：DMR 模式切换/频道选择、CC/TS 显示、TG/PC 选择、联系人列表、RX Group、私呼接听/拒绝、LastHeard/TA/GPS 显示、DMR 过滤设置。
  - OpenRTX 的 UI 线程不应直接调用 radio API；按现有 `sync_rtx` 标志/rtx 配置机制处理（AGENTS.md）。
- 语音提示：`openrtx/src/core/voicePromptUtils.c:116-117,220-229` 已有 DMR/DMR 联系人/TG/TS/CC 的提示逻辑；但 DMR 模式未接入，且 AMBE 提示数据源需替换为 AetherDX 自有方案。
- 测试：`tests/unit` 没有 DMR 测试；`meson.build` 没有 `protocols/DMR` 源。需要新增 Catch2 测试并注册。

### 5.5 当前工作区的未跟踪 DMR 协议文件

在分析时，`git status --short` 显示以下**未跟踪**文件（不在 HEAD；分析当时未见其进入 `meson.build`，随后工作区可能已有并行改动）：

```
openrtx/include/protocols/DMR/{BPTC19696,DMRCRC,DMREmbeddedData,DMRFullLC,DMRLC,DMRShortLC,DMRSlotType,Hamming,QR1676,RS129,dmrDefines,dmrUtils}.h
openrtx/src/protocols/DMR/{BPTC19696,DMRCRC,DMREmbeddedData,DMRFullLC,DMRLC,DMRShortLC,DMRSlotType,Hamming,QR1676,RS129,dmrDefines}.c
```

这些文件看起来是并行阶段 0 的提取产物（例如 `BPTC19696.c` 保留了原始版权/许可证头，但仍有 `.data.$RAM2` 段属性和全局静态数组；`dmrDefines.c` 仍含 `dmrUtils` 风格的常量定义）。**提交前必须**：确认它们是否来自允许的来源、逐文件保留 GPL-2.0-or-later 头、不要包含 `dmrUtils.c` 的 GPL-2.0-only 内容、清理未使用的段属性/全局变量、注册到 `meson.build` 并补测试。本文不修改这些文件，也不把它们当作已完成功能。

---

## 6. 分阶段移植路线与验收指标

> 前提：本路线先固化协议层，再接触硬件；**除非获得合法 AMBE 方案，否则不在阶段 3 之前承诺 DMR 语音**。每个阶段都应保持 `git` 可回退、单独提交/PR，且不要混入无关改动。

### 阶段 0：协议/FEC 模块（无硬件，纯单元测试）

**目标**：在 AetherDX 的 `openrtx/{include,src}/protocols/DMR/` 提供可复用的 BPTC/Hamming/RS129/FullLC/ShortLC/EMB/CRC/QR/SlotType 及位工具，不依赖 `firmware/`、不依赖 HR-C6000。

**任务**：
1. 决定采用 C 还是 C++ class 风格；清理并行 WIP 的链接段属性和全局状态。
2. 实现/移植上述模块；`dmrUtils` 按规范重写；保留合法来源版权/许可头。
3. 增加 `tests/unit/DMR_*.cpp`，覆盖：已知 BPTC 198 位编码/解码、Hamming 单 bit 纠错、RS129 正确/错误校验、FullLC/ShortLC 往返、5-bit CRC/EMB/EMB 4 块重组、QR1676 编解码、边界/错误输入。
4. 在 `meson.build` 的 `openrtx_src`、测试 `executable(...)` 与 `test(...)` 中注册；确保 Linux 与嵌入式编译均无警告。
5. 编译选项遵循 C99/C++14（AGENTS.md）；只增加内存可控的测试/实现。

**验收指标**：
- `meson test` 中所有新 DMR 单元测试通过；旧测试无回归。
- 每个编解码函数有正/反测试和至少一个错误注入/纠错测试；没有未初始化全局状态或不可重入静态缓冲。
- 不新增来自受限内容的二进制/数据；`dmrUtils` 无 GPL-2.0-only 复制；文件头/SPDX 合法。
- 目标 RAM/Flash 增量可在 UV380 预算内（阶段 0 可不启用运行时）。

**风险**：来源审核（尤其 `dmrUtils.c`）、算法位序/端序、OpenGD77 的 `bool[]` 与 AetherDX 字节数组约定不一致、把 MM DVM 的 GPL 代码带入时遗漏版权通知。

### 阶段 1：HR-C6000 DMR 硬件模式（先打通空口搬运，不做 AMBE）

**目标**：UV380 能进入 DMR 模式，C6000 产生/接收 DMR 突发，MCU 能通过 SPI 读到/写入 LC 与 27 B AMBE 占位帧；不做语音合成。

**任务**：
1. 审计现有 `HR_C6000_UV3x0.cpp:126-148` 的 `dmrMode()` 来源/许可证/寄存器值来源；按 HR-C6000 手册或外部文档补充注释；确认 UV380 与 DM1701 差异。
2. 在 `HR_C6000`/`HR_Cx000` 添加 named DMR API：
   - `setDmrMode()`、`setColourCode()`（写页 0x04 `0x1F`）；
   - `readLc()`/`writeLc()`（页 0x02 12 B）；
   - `readAmbe()`/`writeAmbe()`（页 0x03 27 B，注意 SPI0/SPI1 区分）；
   - `enableRxNextSlot()`/`enableTxNextSlot()`/`disableSlot()`、`resetDmr()`；
   - 状态/中断寄存器读取与清除（`0x51/0x52/0x5F/0x82/0x83` 等）。
   - 具体寄存器访问封装在驱动内，`radio_UV3x0.cpp` 不写裸寄存器（AGENTS.md）。
3. 在 `radio_UV3x0.cpp` 的 `OPMODE_DMR` 分支调用 `C6000.dmrMode()`；`radio_enableTx()` 增加 DMR 启动/时隙 TX 路径；确保 `radio_enableRx()`/`radio_disableRtx()` 与 PA、AF、AT1846S 状态一致。
4. 引入平台层 DMR TS/系统中断回调或 rtx 可轮询状态，验证 30 ms 时隙节奏；处理 TS 中断、RX/TX 引脚中断、SYS 中断优先级。
5. 先用固定 AMBE 静音帧/0x00 数据验证，不接声码器；用 DMR 综测仪/另一台 DMR 手台/热点的 MMDVM 串口观察 LC/语音头/终止符。

**验收指标**：
- 送入 DMR 频道后，AT1846S 处于 12.5 kHz DMR、C6000 进入 DMR，PA 仅在时隙需要时开启（无持续载波/无误触发）。
- 能用逻辑分析/SPI 观察/调试日志确认：C6000 每 30 ms 产生 TS 中断；偶发丢失可由同步/超时恢复；不会在 rtx 线程长阻塞。
- 能从真实 DMR 信号读到 Voice LC Header 与 AMBE 27 B；能发送 Voice LC Header、静音 AMBE 帧和 Terminator，另一台 DMR 设备能识别时隙/CC/呼叫（语音内容可暂为静音/无效）。
- 通过 UV380（至少一个 VHF、一个 UHF 频点）与单工/中继模式的基本测试；记录 PA 温度/电流、频率误差、无多余发射。
- 若寄存器序列无法从公开资料验证，暂停在此，不把未验证序列用于发射。

**风险**：C6000 寄存器序列/原厂逆向来源与许可；`dmrMode()` 已存在于目标但未经审计；SPI 事务在 ISR 与 rtx 线程并发；AT1846S DMR 模式与 FM/M17 的差异；UV380 与 DM1701/RD-5R 的板级差异；时隙中断会与现有 RTOS/音频任务冲突。

### 阶段 2：呼叫/LC/过滤/状态机（仍无 AMBE）

**目标**：在阶段 1 基础上实现 `OpMode_DMR`、RTX 配置字段、CC/TS/TG/PC/RXG 过滤、呼叫显示/私呼接听、LastHeard、TX LC header/terminator、repeater wake；AMBE 暂用占位/静音/固定帧，语音暂不可用。

**任务**：
1. 新增 `openrtx/include/rtx/OpMode_DMR.hpp` + `openrtx/src/rtx/OpMode_DMR.cpp`；`rtx.cpp` 注册 `OPMODE_DMR`（可按 `CONFIG_DMR` 开关，但 AGENTS.md 要求不包围模块声明/定义，只 gate 调用或内存字段）。
2. 定义 DMR 运行配置（DMR ID、TG/PC、CC、TS、DMO/RMO、RX Group、过滤设置、TA 开关等）。优先复用 `channel_t.dmr`/`dmrContact_t` 和 `state.channel`；如果放入 `rtxStatus_t`，保持结构体追加/初始化安全，不要塞进通用 `pktDesc`。
3. 在 `OpMode_DMR` 中实现：
   - `enable/disable`：分配/释放 DMR 帧缓冲、C6000/AT1846S 进入/退出 DMR、PA/AF 安全状态；
   - `update`：非阻塞推进 RX/TX/IDLE 状态机；处理 PTT/配置变化；根据 C6000 状态决定 RX/TX；
   - `rxSquelchOpen`：由 CRC/CC/TS/TG/PC 过滤与语音有效状态决定；
   - 呼叫建立：收 Voice LC Header → 解码/显示 DST/SRC/FLCO；发 Voice LC Header/Terminator；私呼/组呼逻辑；
   - TX 时隙：按 30 ms TS 事件写 LC/占位 AMBE；PTT 释放发 Terminator；
   - RMO repeater wake-up（可先只做 DMO，再补 RMO；若不做 RMO，UI/文档要明确）。
4. 集成 CPS/联系人/LastHeard：使用 `channel_t.dmr.contact_index`、`dmrContact_t`、`dmrContactType_t`；CPS 解析/校验（id 范围、CC 0-15、TS 1/2、联系人索引）在边界处做一次校验（AGENTS.md 的外部数据校验原则）。
5. UI 前置：DMR 模式切换/显示、CC/TS、TG/PC、联系人/LastHeard、私呼提示；语言字符串追加要加到所有语言表。

**验收指标**：
- 与商用 DMR 手台（DMO）完成：组呼显示、私呼接听/拒绝/呼叫、PTT 建立/结束、时隙切换、CC 过滤、TS 过滤、TG/PC 过滤、RX Group 过滤；
- 与 DMR 中继（若实现 RMO）完成唤醒/接入/结束；若未实现 RMO，UI 上不能伪装成已支持中继。
- 呼叫建立/结束的延迟与 30 ms 时隙对齐；不出现 rtx 线程长期阻塞导致的 UI/音频掉帧。
- 单元测试覆盖 LC 编解码、过滤条件、状态转换；在 UV380 上跑通至少一个 12.5 kHz DMR 频道。
- 语音可无声（界面仍显示呼叫），但必须明确标注“无 AMBE 语音”。

**风险**：30 ms 时隙与 rtx `update` 节拍/中断延迟；RX/TX 切换 PA 时序；DMR 呼叫状态与 UI/audioPath 的并发；`rtxStatus_t` 结构体扩增影响持久化/测试；`CONFIG_M17` 风格的构建开关与 DMR 依赖关系。

### 阶段 3：语音 codec（AMBE 合法实现）

**目标**：把合法 AMBE+2 编解码接入 DMR，实现语音收发。

**前置条件（硬门槛）**：取得可合法使用/再分发的 AMBE+2 编码/解码方案，或经确认的 HR-C6000 硬件路径；通过项目/法务审查；不得使用 OpenGD77 提取二进制、来源不明的 AMBE 库或原厂固件段。

**任务**：
1. 定义 `DmrCodec` 接口（输入/输出 9 B/27 B 帧，与 `OpMode_DMR` 的 20 ms/320 样本节拍解耦）；为 codec 运行分配可控缓冲/线程/优先级。
2. 在 RX 路径把 27 B 帧拆为 3 个 9 B AMBE 块送入解码；TX 路径把 3 个 9 B 编码结果拼 27 B 写入 C6000；处理静音帧、丢帧/坏帧（CRC 失败）与抖动缓冲。
3. 与 OpenRTX `audioPath`/音频线程集成；验证与语音提示/APRS/其他模式的资源冲突；在 UV380 上做延迟/电流/发热测试。
4. 测试：已知 AMBE 码流通过 codec 往返（若为编解码一体）、静音/削波/丢帧/抖动、双工/半双工切换；与商用 DMR 设备语音互通。

**验收指标**：
- 能与商用 DMR 手台/中继进行可懂语音双向通信；无明显爆音、卡顿、持续静音或失控发射。
- 音频端到端延迟、CPU 占用、RAM/Flash 增量在 UV380 预算内；无 xrun/缓冲区溢出。
- 许可证/专利审查通过；仓库中不包含受限二进制/数据；SBOM/许可清单更新。

**风险**：**最高**。AMBE 编解码的专利/许可/再分发；嵌入式 CPU/RAM 预算；HR-C6000 内部 vocoder 能力/文档是否足够；与 Codec2 的接口不兼容；如果无合法方案，阶段 3 应保持阻塞，不能以“能收 LC”代替语音验收。

### 阶段 4：UI/CPS/嵌入数据/短信（可选扩展）

**目标**：完善 DMR 日常使用体验：DMR ID/联系人管理、RX Group、CC/TS 设置、LastHeard/TA/GPS 显示、扫描/静噪、DMR 过滤、语音提示；短信/数据按规范另行设计。

**任务**：
1. CPS/设置：DMR 字段完整化（ID、过滤、TA、热点、CC/TS、RX Group），追加 `settings` 字段并处理 NVM 兼容；CPS 校验与默认值。
2. UI：DMR 频道/联系人/组呼/私呼界面、LastHeard、TA/GPS、CC/TS、DMR 过滤/扫描、状态图标；UI 不直接调用 radio API。
3. 嵌入数据：实现 DMR LC 嵌入的 TA/GPS（与热点 `DMREmbeddedData` 共享协议层但注意普通 DMR 的 C6000 路径可能只提供 LC/AMBE，需确认硬件是否暴露嵌入数据）；如仅 MMDVM 路径支持，明确边界。
4. SMS/短数据：**OpenGD77 当前快照没有实现**；若需要，按 ETSI TS 102 361 的 UDT/短数据/确认机制设计，增加协议层、UI、状态机和测试；不要从 M17 的 SMSPacket 直接照搬语义（M17 是不同协议）。
5. 语音提示：用 AetherDX 自有、许可证明确的语音数据/合成方案替换 OpenGD77 外部 Flash AMBE 数据；`stringsTable_t` 追加全语言同步。

**验收指标**：
- 用户可在 UV380 上完成 DMR 频道配置、联系人/组呼/私呼、CC/TS、扫描、过滤、LastHeard/TA/GPS 显示；回归 FM/APRS/M17 功能不退化。
- CPS/NVM 升级/回退不破坏 `struct settings`（追加字段、A/B 分区、旧数据可读）；所有语言表/voice prompts 同步。
- 若实现短信，需有协议单元测试 + 双机/主机互通测试；否则文档/UI 明确“不支持 SMS”。

**风险**：范围膨胀、UI/持久化兼容性、C6000 是否暴露嵌入数据、AMBE 语音提示许可、测试覆盖不足。

---

## 7. 给实现者的下一步具体任务

1. **停止/冻结来源不明的复制**：先审当前工作区未跟踪的 `openrtx/{include,src}/protocols/DMR/*`，逐个确认：
   - 是否保留原作者版权 + GPL-2.0-or-later 头；
   - 是否包含 `dmrUtils.c`（GPL-2.0-only）或 OpenGD77 附加限制代码；
   - 删除 `.data.$RAM2`、`bool[]` 全局组合、未使用/注释代码、`hotspot/` 旧 include 路径。
2. **重写 `DmrUtils`**：位/字节 BE/LE、compare；按 AetherDX 风格，不复制 `dmrUtils.c`。
3. **定义 DMR 协议层构建**：将 `BPTC19696/Hamming/RS129/CRC/QR1676/DMRLC/DMRFullLC/DMRShortLC/DMREmbeddedData/DMRSlotType/dmrDefines` 注册到 `openrtx_src`，并在 `tests/unit` 增加 Catch2 测试（先不启用阶段 1 之外代码）。
4. **整理 `dmrDefines`**：去掉 `extern const unsigned int` 全局变量，改成 `constexpr`/常量数组；保留 GPL-2.0-or-later 通知；核对同步字/CRC mask 与 ETSI TS 102 361。
5. **写阶段 1 的 HR_C6000 DMR API 设计文档**（可与本文件并行）：
   - 列出需要的寄存器封装函数、SPI 页、中断/状态；
   - 把 `HR_C6000_UV3x0.cpp:126-148` 的寄存器序列逐条对照数据手册，补来源链接与页码；
   - 确定 TS/SYS 中断在 STM32F405 平台的中断向量/优先级与互斥策略。
6. **把 `OpMode_DMR` 骨架接入 rtx**：先只有 `enable/disable/getID/update`，`update` 不阻塞；在 `rtx.cpp` 的模式 switch 增加 DMR（可先 `#ifdef CONFIG_DMR`），并在 `radio_UV3x0.cpp` 的 DMR 分支取消 `C6000.dmrMode()` 注释（只有在阶段 1 来源审查通过后才允许）。
7. **实现 SPI 数据通路的最小回环**：读/写 12 B LC、27 B AMBE、`0x51/0x52/0x5F/0x82/0x83` 状态；先不接 codec，用日志/测试点验证 30 ms 节拍。
8. **实现 DMO 最小状态机**：收 Voice LC Header → RX/解码 LC/显示；PTT → TX_START → Voice LC Header → 占位 AMBE → Terminator → IDLE；使用阶段 1 的 API，不照抄 OpenGD77 全局状态。
9. **补 CPS/设置边界**：实现 DMR channel/contact 的解析、默认值、校验（CC 0-15，TS 1/2，contact index 有效）；如果修改 `settings`，只追加字段并检查 A/B 分区/语言表。
10. **明确 AMBE 决策点**：在阶段 1/2 期间向项目维护者提交“AMBE 合法方案评估”：可用硬件/授权 SDK/芯片能力/无语音备选；未获结论前不要实现/提交任何来自 OpenGD77 的 codec 二进制、`mbelib` 全量封装或 voice prompt AMBE 数据。
11. **建立验收环境**：至少一台商用 DMR 手台（DMO）、一台 DMR 中继或 MMDVM 热点、UV380 VHF/UHF 频点、频谱/功率计、逻辑分析仪/SPI 抓取；每个阶段记录测试日志/版本/频点/结果。
12. **文档维护**：阶段 0 完成后更新本文的“当前工作区验收状态”；阶段 1/2/3 分别补充寄存器来源、协议测试向量、已知限制（尤其无 AMBE 时的行为）。

---

## 8. 参考文件与核对范围

### 8.1 OpenGD77 本文件核对的关键路径

- 普通 DMR：`firmware/source/functions/trx.c`、`firmware/source/hardware/HR-C6000.c`、`firmware/include/hardware/HR-C6000.h`、`firmware/source/dmr_codec/*`、`firmware/include/dmr_codec/*`、`firmware/source/functions/voicePrompts.c`、`firmware/include/functions/voicePrompts.h`。
- Codeplug/设置：`firmware/source/functions/codeplug.c`、`firmware/include/functions/codeplug.h`、`firmware/source/functions/settings.c`、`firmware/include/functions/settings.h`。
- UI：`firmware/source/user_interface/uiChannelMode.c`、`uiUtilities.c`、`uiPrivateCall.c`、`menuContactList.c`、`menuContactDetails.c`、`menuLastHeard.c`、`uiTxTgPcContactOwnId.c`、`menuOptions.c`、`menuChannelDetails.c`。
- 热点：`firmware/source/hotspot/{BPTC19696,Hamming,RS129,DMRLC,DMRFullLC,DMRShortLC,DMRSlotType,DMREmbeddedData,CRC,QR1676,dmrDefines,dmrUtils,uiHotspot}.c` 及对应 `firmware/include/hotspot/*.h`；USB 入口 `firmware/source/usb/usb_com.c`、`virtual_com.c`。
- 许可证/构建：`README.md`、`firmware/readme.md`、`firmware/linkerdata/readme.txt`、`firmware/linkerdata/disclaimer.txt`、`firmware/source/dmr_codec/codec_bin.S`、`firmware/linkerscripts/firmware*.ld`、`firmware/Makefile`。

### 8.2 目标 AetherDX/OpenRTX 本文件核对的关键路径

- RTX/模式：`openrtx/include/rtx/rtx.h`、`openrtx/src/rtx/rtx.cpp`、`openrtx/include/rtx/OpMode.hpp`、`openrtx/include/rtx/OpMode_M17.hpp`、`openrtx/src/rtx/OpMode_M17.cpp`。
- 基带：`platform/drivers/baseband/radio_UV3x0.cpp`、`HR_C6000_UV3x0.cpp`、`HR_C6000.h`、`HR_Cx000.h`、`HR_C6000.cpp`、`HR_C6000_CS7000.cpp`、`HR_C6000_GDx.cpp`。
- 协议分层参考：`openrtx/include/protocols/M17/`、`openrtx/src/protocols/M17/` 的 `Modulator/Demodulator/FrameEncoder/FrameDecoder/ConvolutionalEncoder/Viterbi/Golay/Interleaver/Utils`；`meson.build:67-88` 的源注册与 `tests/unit/M17_*.cpp`。
- 音频：`openrtx/src/core/audio_codec.c`（Codec2 3200）、`openrtx/include/core/audio_path.h`、`openrtx/src/core/audio_path.c`。
- CPS/设置：`openrtx/include/core/cps.h:106-144,225-277`、`openrtx/src/core/cps.c`、`openrtx/include/core/settings.h:95-120`、`openrtx/src/core/state.c:109-116`。
- UI/语音提示：`openrtx/src/ui/default/ui_main.c:135-138,345`、`ui_menu.c:1027-1028,1773-1774`、`ui.c:1178-1181`、`openrtx/src/core/voicePromptUtils.c:116-117,220-229`。
- 构建/测试：`meson.build`（分析时 `openrtx_src` 只有 M17/APRS，`codec2` 依赖；并行阶段 0 可能已改动）、`tests/unit/*`。

### 8.3 核对结论摘要

- **普通 DMR 收/发时序、状态机、中断/时隙、MCU↔C6000 分工**：已按 `trx.c` 与 `HR-C6000.c` 逐函数核对，见第 2 节。
- **热点 FEC/LC 模块 API/依赖**：已按各 `.h` 与 `.c` 函数定义核对，见第 3 节；普通 DMR 不调用这些模块（只共享 `dmrDefines.h` 常量）。
- **AMBE/许可证**：已核对 `codec.h/c`、`codec_bin.S`、`linkerdata/readme.txt`、`mbelib.c`、根/固件 README 与 LICENSE；结论见第 0、4 节。
- **AetherDX 差距**：已核对 rtx、UV380 基带驱动、Codec2、CPS/settings/UI 与构建文件；结论见第 5 节。
- **未执行**：未编译、未链接、未在硬件上验证；所有硬件时序/寄存器结论均为静态源码分析，需按阶段 1/2 实测确认。
