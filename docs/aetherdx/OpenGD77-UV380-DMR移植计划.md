<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenGD77 MD-UV380 普通 DMR 引擎移植到 AetherDX RTX 的计划

- 日期：2026-12-15
- 范围：TYT MD-UV380（STM32F405 + HR-C6000 + AT1846S）上的**普通 DMR**（DMO/RMO 手持台，非热点）。
- 目标：把 OpenGD77 的 DMR 时隙引擎、LC/呼叫处理、TX/RX 时序移植进 AetherDX/OpenRTX 的 `OpMode` + 平台驱动分层；AMBE 语音 codec 只定义接口，不在本文实现。
- 参考树（只读）：`D:\tyt uv380\opengd77-ref\OpenGD77-MDUV380-20260131\OpenGD77_MDUV380_DM1701_20260130\MDUV380_firmware`。下文 `OpenGD77/...` 均相对该树。
- 本报告起初只做静态分析；随后按本文阶段 1 实现了只收 DMR 引擎、`OpMode_DMR`、RTX/UI 接入和 USB VCOM 调试（尚未上机验证）。
- **M1 实施状态（2026-12-15）：** `platform/drivers/baseband/HR_C6000_DMR_UV3x0.cpp` 实现 EXTI0/1/2、worker 时隙状态机和 LC 捕获；`OpMode_DMR` 已注册到 RTX，UI 可切换 DMR 并显示 TG/PC/SRC/CC/TS；`DMR?`/`DMRRST` 调试命令已加入现有 VCOM 线程。TX、AMBE 语音、呼叫过滤/CPS 菜单仍是后续阶段。

---

## 0. 结论速览

1. **普通 DMR 的核心不是协议解调**，而是 HR-C6000 的 30 ms 时隙控制：MCU 在 EXTI 中断里维护 `slotState`，读写 C6000 的 LC（page 0x02）和 AMBE（page 0x03），并通过 `0x40/0x41/0x50` 切换收发/突发类型。M1 已加入只收运行时，TX 路径仍未实现。
2. **推荐三层结构**：
   - 平台层 `HR_C6000` 低层 DMR API（已加入，编译通过；尚未上机验证）+ **独立 DMR 引擎/工作线程**（处理 EXTI、30 ms 时隙、SPI、TX 突发节奏）；
   - `openrtx/src/rtx/OpMode_DMR`（策略/适配：PTT、CC/TS/TG/PC 过滤、`rtxStatus_t` 快照、audioPath/codec 接口）；
   - 现有 `openrtx/src/protocols/DMR/`（LC/EMB/FEC 解析与未来语音帧参数）。
3. **最小里程碑可行**：进入 DMR、接 C6000 TS/SYS 中断、读 LC、显示呼叫信息；**不需要 AMBE，也不需要第二路 SPI**。
4. **驱动/M1 进展与剩余硬缺口**（已实现并编译通过，尚未上机）：
   - V_SPI（SPI2：PB12 CS，PB13/14/15）、`c6000_vspi`、SPI2 5.25 MHz 初始化及 `HR_C6000` 的 LC/AMBE/状态 API 已加入；`dmrMode()` 已按 OpenGD77 `SetDMR`/`InitDigitalDmrRx` 调整。
   - M1 已加入 `HR_C6000_DMR_UV3x0.cpp` 的 EXTI0/1/2 + worker 接收状态机、`CONFIG_DMR`、`OpMode_DMR`、RTX/UI 接入和 `DMR?`/`DMRRST` VCOM 调试。**尚未上机验证**；TX、AMBE 语音、呼叫过滤、完整 CPS/LastHeard UI 仍待后续阶段。驱动侧 API 仍在互斥锁 + 位操作下工作，**不能从 ISR 调用**；寄存器序列需要实机确认，未确认前不能发射。
5. **30 ms 方案**：EXTI0/1/2 只做“清中断 + 事件标记 + 唤醒”，由高优先级 DMR 工作线程完成 C6000 SPI 和时隙状态机；不把 OpenGD77 的 ISR/FreeRTOS 逻辑原样搬进中断。Miosix 下参考 `platform/drivers/backlight/backlight_MDx.c`、`platform/drivers/chSelector/chSelector_UV3x0.c` 的 C++ 符号名 ISR 写法。
6. **许可**：复用 OpenGD77 自有代码需保留原 BSD 头、版权声明，并记录 2026-12-15 维护者许可；MMDVM 派生模块保持 GPL-2.0-or-later；不得带入 AMBE codec 二进制/原厂固件片段。详细见 §3.6。

---

## 1. OpenGD77 普通 DMR 引擎剖析

### 1.1 文件与分工

| 文件 | 作用 |
| --- | --- |
| `OpenGD77/application/source/hardware/HR-C6000.c` | DMR 引擎主体：初始化、EXTI 处理、LC、时隙状态机、CC/TS 同步、TX 状态机、RMO 唤醒、1 ms 任务 |
| `OpenGD77/application/source/functions/trx.c` | 模式/频率/PA、`trxTransmissionEnabled`、DMR ID/TG/TS/CC、TX/RX 切换、DMR 专用快速 PA 接口 |
| `OpenGD77/application/source/hardware/radioHardwareInterface.c` | `radioSetMode`/`radioSetTx`/`radioSetRx`/`radioFastTx`、AT1846S 与 PA 引脚时序 |
| `OpenGD77/application/source/functions/sound.c` | I2S/声音缓冲、`soundTickRXBuffer`、AMBE 解码数据进入播放，DMR RX AGC |
| `OpenGD77/application/source/functions/settings.c` / `include/functions/settings.h` | `dmrCcTsFilter`、`dmrDestinationFilter`、`privateCalls`、`dmrCaptureTimeout`、`micGainDMR` 等 |
| `OpenGD77/application/source/user_interface/uiUtilities.c` | QSO 显示、DMR ID/联系人查找、Talker Alias/GPS 文本解析；UI 状态全局 `uiDataGlobal` |
| `OpenGD77/Core/Src/stm32f4xx_it.c` | `HAL_GPIO_EXTI_Callback`：EXTI0/1/2 → TS/SYS/TX 处理 |
| `OpenGD77/Core/Inc/main.h`、`Core/Src/main.c` | UV380 的 C6000 中断引脚 PC0/PC1/PC2，第二 SPI（SPI2/PB12-15） |
| `OpenGD77/application/source/interfaces/spi.c` | SPI0 位操作（page/reg/byte），SPI1 硬件 SPI（page/reg/array） |

数据流：

```
天线 → AT1846S/HR-C6000 DMR 物理层
        │ EXTI(TS/SYS/TX)
        ▼
MCU: slotState 时隙状态机（HR-C6000.c）
        ├─ C6000 page 0x02 LC 12B  (U_SPI)
        ├─ C6000 page 0x03 AMBE 27B (V_SPI/SPI2)
        ├─ C6000 page 0x04 状态/控制 (U_SPI)
        └─ codecInit/codecDecode/codecEncodeBlock（FreeRTOS + 软件 AMBE）
               ↕
         声音缓冲/I2S/语音提示/UI 全局状态
```

### 1.2 初始化与模式切换

- `HRC6000Init()`（`HR-C6000.c:361-434`）：
  - 上电、PLL/时钟、page 0x04 初始化序列、`SPI0WritePageRegByteArray(0x03, 0x00, 128×0x7F)` 清 “open music” 缓冲；
  - 写入 DMR ID/地址、page 0x01 辅助配置、MS 同步字 `MS_sync_pattern`；
  - 末尾 `0x04/0x11=0x80`、`0x04/0x81=0x19`（中断掩码）、`0x04/0x85=0x00`，并调用 `HRC6000SetMicGainDMR()`、`HRC6000ClearActiveDMRID()`。
- `HRC6000SetDMR()`（`HR-C6000.c:2857-2875`）：恢复 FM 改动过的寄存器：`0x01=0xF0`、`0x45/0x46` 校准增益、`0x10=0x6E`（DMR/Tier2/Timeslot/Layer2/Repeater/Aligned/Slot1）、`0xE0=0xC9`、`0xE4=0x20+micGainDMR`、`0x26=0xFD`。
- `HRC6000InitDigital()`（`:2099-2131`）：清状态与音频、LED，调用 `HRC6000InitDigitalDmrRx()`，打开 C6000 EXTI 中断，`codecInit(false)`。
- `HRC6000InitDigitalDmrRx()`（`:2044-2064`）：`HRC6000SetDMR()`，`0x40=0xC3`（DMR TX+RX、Passive Timing、Normal），`0x41=0x20/0x00/0x20/0x50`（同步失败复位/复位/复位/下一时隙接收）。
- `HRC6000TerminateDigital()`（`:2133-2144`）：关音频、LED、重置数字状态；不直接关 C6000 电源。
- 分析时工作区中的 `HR-C6000_UV3x0.cpp` 已把 `dmrMode()` 调整为上述 OpenGD77 序列（`0x10=0x6E`、`0x40=0xC3`、`0x41=0x20/0x00/0x20/0x50`、`0x5F=0xF0` 等），该改动已编译通过（尚未上机验证）；**仍需实机验证后才能发射**。

### 1.3 UV380 的中断模型

`HAL_GPIO_EXTI_Callback()`（`OpenGD77/Core/Src/stm32f4xx_it.c:363-385`）只在 `trxGetMode()==RADIO_MODE_DIGITAL` 时处理：

| EXTI | 引脚（`Core/Inc/main.h:121-129`） | 处理函数 | 主要动作 |
| --- | --- | --- | --- |
| EXTI0 | PC0 `TIME_SLOT_INTER` | `hrc6000TimeslotInterruptHandler()` | 读 CACH `0x52`、TS 时间码同步、`slotState` 推进、收发切换、TX 结束判定 |
| EXTI1 | PC1 `SYS_INTER` | `hrc6000SysInterruptHandler()` | 读 `0x82` 中断标志、`0x52` CC，分发发送拒绝/开始/结束、接收数据（LC/AMBE）、异常退出，最后写 `0x83` 清标志 |
| EXTI2 | PC2 `RF_TX_INTER` | `hrc6000TxInterruptHandler()` | 启动/快速打开 DMR TX（`trxActivateDMRTx`/`trxFastDMRTx`），记录 `trxDMRstartTime` |

UV380 **没有 RF_RX 中断**，所以 `hrc6000TimeslotInterruptHandler()` 开头用 `trxIsTransmittingDMR && (ticks - trxDMRstartTime > 20ms)` 在时隙中断里关 TX（`HR-C6000.c:1485-1489`），注释明确说明这一点。`hrc6000RxInterruptHandler()` 在 UV380 只是兼容函数，由 TS 中断调用。

ISR 内直接做的重工作（移植时必须拆出）：
- 多字节 SPI 读写（`SPI0ReadPageRegByte`/`SPI0WritePageRegByteArray`/`SPI1ReadPageRegByteArray`）；
- 调用 `codecInit()`/`codecDecode`/`codecEncodeBlock`/`soundReceiveData`/`soundTickRXBuffer`；
- 操作 `audioAmp*`、`LedWrite`、`uiDataGlobal`、`voicePrompts*`、`lastHeard*`；
- 维护 `trxIsTransmittingDMR`、`trxDMRstartTime` 等 `volatile` 全局变量。

### 1.4 时隙状态机

主要状态（`DMR_STATE_*`，见 `HR-C6000.c`）：

- RX：`IDLE → RX_1 → RX_2 → RX_1 …`；收到 Terminator 或超时进入 `RX_END → IDLE`。
- TX：`TX_START_1 → TX_START_2 → TX_START_3 → TX_START_4 → TX_START_5 → TX_1 ↔ TX_2`；PTT 释放后 `TX_END_1 → TX_END_2 → TX_END_3_DMO/RMO`。上电先发 Voice LC Header，再发 6 个语音帧（`txSequence` 0..5），最后 Terminator。
- RMO 唤醒：`REPEATER_WAKE_1/2/3`，发送 `0xB8` LC（含 DMR ID）、`0x50=0x30`，等待中继返回时间码翻转 3 次，重试周期 600 ms。

关键细节：
- TS 处理从 `0x52` 的 bit2 取 CACH 时间码；`tsAgreed/tsDisagreed`、`TS_STABLE_THRESHOLD=4`、`TS_IS_LOCKED=6`；失配 4 次重同步（`:1499-1589`）。
- 收到 CRC 有效且 `0x51` 表示的数据帧时：
  - `0x51` bits[4:7]=数据类型/语音序号，bits[0:1]=SyncClass，bit2=CRC，bit3=Privacy；
  - `0x5F` bits[0:1]=SyncType，用于 DMO/RMO 自动判断；
  - Terminator（SyncClass=DATA、type=2）在 DMO 下接受；RX 语音帧在 `slotState==RX_1` 时才处理；
  - 通过 `SPI1ReadPageRegByteArray(0x03,...)` 读 27 B AMBE 到 `DMR_frame_buffer + LC_DATA_LENGTH`；
  - LC 在 `hrc6000HandleLCData()` 中读 page 0x02 的 12 B。
- PTT 起始在 1 ms 任务里（不在 ISR）：
  - `hrc.transmissionEnabled = trxTransmissionEnabled`；
  - 空闲时进入发送：关 C6000 中断、等待 `hrc.inIRQHandler` 退出、`codecInit`、写 `0x21=0xA2`（Polite + 清编码缓冲）、`0x22=0x86`（启动 Vocoder 编码，I2S 模式），再写 `0x40=0xE3`（TX+RX enable、Active Timing）。
- TX 突发由 TS 状态机写：
  - `0x50=0x10`：Voice LC Header；
  - `0x50=0x08+(txSequence<<4)`：语音帧 0..5；
  - `0x50=0x20`：Terminator with LC；
  - `0x41=0x80`：下一时隙发送；`0x41=0x00`：下一时隙空闲；`0x41=0x50`：下一时隙接收。
- 超时恢复：`hrc6000Tick()` 每 ms 递增 `interruptTimeout`，达到 `INTERRUPT_TIMEOUT=200` 重新初始化数字模式（`:2326-2364`）；TS 处理里还有 `tickCount`（IDLE 20 / RX 13 个时隙超时）。

### 1.5 LC、呼叫过滤与显示

- `hrc6000HandleLCData()`（`:669-782`）：
  - 读 12 B LC；要求 CRC 有效、`ccHold`、`tsAgreed > 4`；
  - `LCBuf[0] == TG_CALL_FLAG` 或 `PC_CALL_FLAG`；`receivedTgOrPcId` 取 `LC[0]<<24 | LC[3..5]`，`receivedSrcId` 取 `LC[6..8]`；
  - 经 `HRC6000CheckTalkGroupFilter()`、CC 过滤、时间码过滤后，再等 `QSODATA_THRESHOLD_COUNT=2` 个 sequence #1 才更新 `DMR_frame_buffer`/UI；
  - 软件有“首次读出的 LC 是上一呼叫的旧值”的处理：`previousLCBuf` 去重 + 延迟 2 帧；移植时保留该去抖逻辑。
- `HRC6000CheckTalkGroupFilter()`（`:518-577`）：
  - 私呼（`PC_CALL_FLAG`）受 `privateCalls` 与 `dmrDestinationFilter` 控制；`DMR_DESTINATION_FILTER_NONE` 收全部私呼，其它模式只接受本机 DMR ID；
  - `ALL_CALL_VALUE` 绕过过滤；
  - `dmrDestinationFilter`：`TG` 比对当前 TG、`DC` 用联系人表、`RXG` 查当前 RX Group 并包含当前 TG。
- CC/TS 过滤：`hrc6000CheckColourCodeFilter()` 比对 `rxColorCode` 与 `trxGetDMRColourCode()`；`hrc6000CheckTimeSlotFilter()` 处理 `dmrCcTsFilter` 的 CC/TS 位与 RMO 捕获时隙。
- CC 锁定：SYS 中断里读取 `0x52` CC，连续匹配计数 `CC_PROBE_MAX_COUNT` 后 `ccHold=true`；否则 5 s 后释放（`CC_HOLD_TIME=5000`）。
- UI/附件：
  - `uiUtilities.c` 的 `uiUtilityRenderQSOData`/`uiUtilityRenderQSODataAndUpdateScreen`、`dmrIDLookup`、`contactIDLookup`、`displayContactTextInfos` 处理 LC/内嵌数据（Talker Alias/GPS）；
  - `uiDataGlobal.rxBeepState`、`displayQSOState`、`PrivateCall.state` 控制提示音/界面；
  - `voicePromptsTick` 从 HR-C6000.c 调用；这些都与 DMR 引擎耦合，AetherDX 必须解耦。

### 1.6 TX/RX 与 PA 时序

- `trx.c`：
  - `trxSetFrequency(fRx,fTx,dmrMode)`（`:643-713`）根据收发同频选择 `DMR_MODE_DMO`，异频选择 `DMR_MODE_RMO`；数字模式改动频率会 `HRC6000TerminateDigital()`/重新 `HRC6000InitDigital()`。
  - `trxSetTX()`（`:743-753`）设置 `trxTransmissionEnabled=true`；模拟模式才立即 `trxActivateTx`，DMR 由 TX 中断/Tick 启动。
  - `trxActivateDMRTx()`（`:789-793`）→ `trxActivateTx()` + `trxIsTransmittingDMR=true`；`trxFastDMRTx()`（`:796-798`）→ `radioFastTx()`。
  - 1 ms 任务 `hrc6000TaskFunction()`（`:2616-2638`）把 `trxTransmissionEnabled` 同步进引擎，并调用 `hrc6000Tick()`。
- `radioHardwareInterface.c`：
  - `radioSetTx()`（`:296-343`）在数字模式调用 `HRC6000SetDMR()`，AT1846S 写 `0x30=0xC6`（Digital Tx），PA_EN/SEL 上电；
  - `radioSetRx()`（`:375-...`）关 PA、开 LNA、AT1846S `0x30=0x26`；
  - `radioFastTx()`（`:346-373`）只切 PA_EN 与 AT1846S `0x30` 的 `0xC6/0x26`，供 30 ms 突发使用；
  - 注意 AetherDX 的 `radio_enableTx()` 有一次 50 ms `sleepFor`，不能用于 DMR 30 ms 时隙；DMR 需要独立的快速 PA 接口。
- LED/audio amp/beep 都不应留在 DMR 引擎里；AetherDX 由 OpMode/UI 处理。

### 1.7 外部依赖清单（不能直接带入 AetherDX）

| 依赖 | 在 HR-C6000.c 中的用途 | AetherDX 对应/处理 |
| --- | --- | --- |
| `ticksGetMillis()`、`ticksTimerStart`、`addTimerCallback` | 20 ms TX 截止、CC 保持、29 ms TX 回调 | 用 AetherDX `getTick()`/Miosix 定时器；TX 回调改为 worker 定时事件 |
| `Task_t`、`xTaskCreate`、`vTaskDelay`、`taskENTER_CRITICAL` | 1 ms 任务、保护音频缓冲 | Miosix 线程/信号量/原子；DMR 引擎自带 worker |
| `SPI0*`/`SPI1*` | LC、状态、AMBE 数据 | AetherDX C6000 驱动（工作区已加 V_SPI 与 `readDmr*` API）；ISR 不可锁互斥量 |
| `codecInit/codecDecode/codecEncodeBlock` | 软件 AMBE 编解码 | 定义 `DmrCodec` 接口；阶段 3 再实现 |
| `wavbuffer_*`、`sound*`、`I2S` | PCM 缓冲和播放/采集 | AetherDX `audioPath` + `Cx000_dac`/ADC；DMR 只暴露 27 B 帧 |
| `nonVolatileSettings.*`、`settingsUsbMode`、`settingsIsOptionBitSet` | CC/TS、目标过滤、私呼、超时、Mic/DMR AGC | 追加 AetherDX `settings` 字段；热点分支删除 |
| `currentChannelData`、`currentRxGroupData`、`codeplugContactsContainsPC` | 频道/联系人/RXG 过滤、DMR ID | AetherDX `channel_t.dmr`、`dmrContact_t`、CPS 查询 |
| `trxTransmissionEnabled`、`trxIsTransmittingDMR`、`trxDMRstartTime`、`trxTalkGroupOrPcId`、`trxDMRID` | PTT/发送跟踪、TX LC 源/目的 | 由 OpMode/`rtxStatus_t` 提供；不要全局散落 |
| `trxGetMode/TimeSlot/ColourCode`、`trxSetDMRColourCode`、`trxSetFrequency` | 模式/CC/TS 判定 | OpMode/radio API 提供 |
| `audioAmp*`、`Led*`、`uiDataGlobal`、`lastHeard*`、`voicePrompts*`、`monitorModeData` | 音频放大、LED、提示音、偏移显示、监视模式 | 全部移到 OpMode/UI/事件层；引擎不直接操作 |
| `hotspot` 分支（`settingsUsbMode==USB_MODE_HOTSPOT`、`hotspotRxFrameHandler`、`deferredUpdateBuffer` 热点用） | 同一文件中的热点通路 | 不移植；普通 DMR 只保留非热点分支 |

---

## 2. AetherDX RTX/平台现状

### 2.1 RTX 运行时

- `openrtx/src/rtx/rtx.cpp`：
  - 静态持有 `OpMode_FM fmMode`、`OpMode_M17 m17Mode`，`currMode` 指向当前实现；
  - `rtx_task()` 只负责：取新配置、比较/切换 `opMode`、调用 `radio_setOpmode()`、`currMode->disable()/enable()`、`radio_updateConfiguration()`，然后 `currMode->update(&rtxStatus, reconfigure)`（`:97-207`）；
  - 配置用 `memcpy(&rtxStatus, newCnf, sizeof(rtxStatus_t))`（`:106`），**DMR 字段必须加入 `rtxStatus_t` 并由 UI 线程填好**，不能在别处偷偷修改；
  - `OPMODE_DMR = 2` 已存在，但 switch（`:143-157`）没有 DMR，会落到 `noMode`。
- `openrtx/include/rtx/OpMode.hpp`：接口为 `enable/disable/update/getID/rxSquelchOpen/addPacketRx/addPacketTx`；`update()` 由 rtx 线程周期性调用，**不得做长时间阻塞/等待**。M17 仅在 offState 里 `sleepFor(0,30)`（`OpMode_M17.cpp:218`）。
- 线程：`openrtx/src/core/threads.c`
  - RTX 线程 `rtx_threadFunc()`（`:186-200`）循环调用 `rtx_task()`，无固定周期；在 Miosix 上设置 `THREAD_PRIO_HIGH`（`:221-226`）；
  - UI 线程 40 Hz（25 ms，`:123-125`），主线程 5 ms（`:175-177`）；
  - UI 通过 `rtx_configure()` 同步配置（`:84-115`），不直接调用 radio API。
- AetherDX 的 `OpMode_M17` 展示了可复用的模式：
  - `enable()` 初始化 codec/模块，`disable()` 释放 audioPath、`radio_disableRtx()`；
  - RX 用 `audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX)` + `codec_startDecode`；
  - TX 用 `audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX)` + `codec_startEncode`；
  - `rxSquelchOpen()` 返回数据有效标志。DMR 可以照此接 audioPath，但 27 B AMBE 与 20 ms/时隙节拍需另做 DMR codec 缓冲，不能复用 `codec_pushFrame` 的 M17 语义。

### 2.2 平台/驱动现状

- `platform/drivers/baseband/radio_UV3x0.cpp`：
  - `radio_setOpmode(OPMODE_DMR)`（`:103-107`）只设置 AT1846S DMR 模式与 12.5 kHz，`C6000.dmrMode()` 被注释；
  - `radio_enableRx()`（`:145-183`）通用 AT1846S 配置，未处理 C6000 DMR RX 启动；
  - `radio_enableTx()`（`:185-269`）只处理 FM/M17，且有 50 ms 固定睡眠（`:237`），不适合 DMR；
  - `radio_disableRtx()`（`:271-289`）只调 `C6000.stopAnalogTx()`，无 DMR 停止；
  - `radio_updateConfiguration()`（`:291-363`）已考虑数字模式的 `sendQrange` 选择，但未验证 DMR。
- `platform/drivers/baseband/HR_C6000_UV3x0.cpp`（已编译通过，尚未上机验证）：`dmrMode()` 已按 OpenGD77 `HRC6000SetDMR()`/`InitDigitalDmrRx()` 改写为 `0x10=0x6E`、`0x40=0xC3`、`0x41=0x20/0x00/0x20/0x50`、`0x5F=0xF0` 等，并在源码头记录 OpenGD77 来源/许可。**仍需实机验证**。
- 引脚：`platform/targets/MD-UV3x0/pinmap.h` 原有 DMR_CS/CLK/MOSI/MISO（PE2-5）与 DMR_SLEEP（PE6）；工作区并行改动已增加：
  - V_SPI：PB12（V_SPI_CS）、PB13/14/15（SPI2 SCK/MISO/MOSI）；
  - `hwconfig.c` 已增加 `c6000_vspi`（`SPI_STM32_DEVICE_DEFINE(c6000_vspi, SPI2, ...)`），`platform.c` 初始化 SPI2 5.25 MHz；`HR_C6000` 构造函数接收 `uSpi/uCs` 与 `vSpi/vCs`。
  - **仍缺少**：C6000 中断 PC0/PC1/PC2（TS/SYS/TX）以及对应 EXTI 配置；如走 I2S 音频，OpenGD77 还用到 PA15/PC10/11/12（I2S3），AetherDX 尚未声明/初始化。
- `platform/targets/MD-UV3x0/hwconfig.c:30-75`：
  - C6000 用 `spi_bitbang`/custom `spiC6000_func`，每位 `__disable_irq()`，经 `SPI_CUSTOM_DEVICE_DEFINE(..., &c6000_mutex)` 加锁；
  - `ScopedChipSelect`（`HR_Cx000.h:310-334`）获取 SPI 互斥量；`writeReg/readReg/sendAudio` 都走它；
  - 结论：**普通 C6000 API 不能从 ISR 调用**；需要线程上下文，或新增专门的 ISR-safe 路径。
- `platform/targets/MD-UV3x0/hwconfig.h`：`CONFIG_M17` 被注释；分析时仍没有 `CONFIG_DMR`。工作区已声明 `extern const struct spiDevice c6000_vspi;`。
- 音频：
  - 输入：麦克风 `SOURCE_MIC` → STM32 ADC2 通道 3（`audio_MDx.cpp` inputDevices）；
  - 输出：`Cx000_dac` 驱动，把 PCM 写入 C6000 DAC FIFO（`Cx000_dac.cpp` 的 4 ms task）；
  - `audioPath` 提供 `SOURCE_MIC→SINK_MCU`（TX）与 `SOURCE_MCU→SINK_SPK`（RX）；
  - 没有 I2S/C6000 音频驱动；AetherDX 当前 DMR 语音输出若走 Cx000 DAC，需要验证在 DMR 模式/寄存器 `0x06/0xE0` 下是否冲突。
- 中断先例：`platform/drivers/chSelector/chSelector_UV3x0.c` 直接设置 EXTI11/14 并使用 `_Z20EXTI15_10_IRQHandlerv` 形式的 C++ 符号 ISR；`backlight_MDx.c` 用 `TIM1_TRG_COM_TIM11_IRQHandler`。EXTI0/1/2 目前空闲（UV380 的 chSelector 用 11/14）。
- 已有 DMR 协议：`openrtx/src/protocols/DMR/`（BPTC19696、DMRCRC、DMREmbeddedData、DMRFullLC、DMRLC、DMRShortLC、DMRSlotType、Hamming、QR1676、RS129、dmrUtils），以及 `openrtx/include/protocols/DMR/`；`meson.build:1415-1440` 只加入独立 `dmr_protocol_test`，**尚未进入固件链接**。这些模块可被 LC/EMB 解析复用。
- CPS/设置/UI：
  - `channel_t.dmr` 已有 `rxColorCode/txColorCode/timeslot/contact_index`；`dmrContact_t` 已有 id/contactType（`openrtx/include/core/cps.h:107-144`）；
  - `settings` 没有 DMR ID/过滤/私呼/超时/AGC 字段（`openrtx/include/core/settings.h:95-120`）；
  - UI `ui_main.c:135-138` 有 `DMR TG%s` 占位，但没有真实 DMR 数据显示；`ui.c` 模式切换未接入 DMR；
  - 语音提示已有 DMR 相关词条/工具，但未接线。

### 2.3 AetherDX 侧缺口汇总

1. `OpMode_DMR` + `rtx.cpp` 注册 + `rtxStatus_t` DMR 字段。
2. C6000 DMR 模式/寄存器序列的实机验证（并行改动已按 OpenGD77 对齐，但未验证）。
3. PC0/PC1/PC2 EXTI 与 ISR 桥接；I2S 引脚（若走 I2S 音频）。
4. DMR 工作线程/时隙状态机；线程安全 SPI 仲裁（V_SPI 已由并行改动加入）。
5. DMR 快速 PA/RX 切换（取代 `radio_enableTx` 的 50 ms 路径）。
6. AMBE codec 抽象/合法实现；DMR 专用抖动缓冲。
7. DMR 设置/CPS/UI/语音提示；DMO 再 RMO。

---

## 3. 目标架构与关键决策

### 3.1 分层（推荐）

```
┌────────────────────────────── openrtx/ ──────────────────────────────┐
│ UI (ui_main/ui_menu/ui_state)                                        │
│        ▲ rtx_getStatus() 只读快照（DMR 字段）                         │
│ OpMode_DMR  (openrtx/src/rtx/OpMode_DMR.cpp)                         │
│   PTT/配置、CC/TS/TG/PC 过滤、状态/UI 字段、音频开关、TX LC 策略       │
│        │ 仅调用接口：DmrEngine 事件 + radio_* + audioPath + DmrCodec  │
│ DmrEngine 接口 (openrtx/include/interfaces/dmr.h)                    │
│   事件：LC/AMBE/TX_REQUEST/RX_SYNC/TIMEOUT；配置：CC/TS/DMO-RMO       │
└──────────────────────────────────────────────────────────────────────┘
┌───────────────────────────── platform/ ─────────────────────────────┐
│ platform/drivers/baseband/HR_C6000  (低层 page/寄存器 API)           │
│ platform/drivers/baseband/HR_C6000_DMR  (时隙状态机 + worker)        │
│ platform/drivers/baseband/HR_C6000_DMR_UV3x0 (EXTI0/1/2、引脚)       │
│ platform/drivers/baseband/radio_UV3x0 (PA/RX/TX、AT1846S、C6000)     │
│ platform/targets/MD-UV3x0/{pinmap,hwconfig}                          │
└──────────────────────────────────────────────────────────────────────┘
```

- **OpMode_DMR 只做策略，不碰 HR-C6000 寄存器**；平台引擎只做传输/时序，不碰 UI/联系人/设置。这样 AetherDX AGENTS.md 的“radio 驱动不做策略、UI 不调 radio”规则可以保持。
- `CONFIG_DMR` 只加在 MD-UV3x0 的 `hwconfig.h`；`rtx.cpp` 的 DMR case/include 用 `#ifdef CONFIG_DMR`（与 M17 一致）。`OpMode_DMR.cpp` 与平台引擎加入 `mduv3x0_src`（不要加入全局 `openrtx_src`，否则无 DMR 的平台缺符号）；不要用 `#ifdef` 包住整个模块声明/定义。

建议的接口形状（示例，不是最终命名）：

```c
/* openrtx/include/interfaces/dmr.h */
struct dmrFrame {
    uint8_t  lc[12];        /* 12 byte LC 或全 0 */
    uint8_t  ambe[27];      /* 27 byte AMBE 占位/数据 */
    uint8_t  slot;          /* 0/1 */
    uint8_t  sequence;      /* 语音帧序号 1..6 */
    uint8_t  colourCode;
    uint8_t  kind;          /* LC / VOICE / TERMINATOR / TIMEOUT */
    bool     crcOk;
};

struct dmrConfig {
    uint32_t selfId;
    uint32_t destId;        /* TG 或 PC */
    uint8_t  colourCode;
    uint8_t  slot;
    uint8_t  mode;          /* DMO / RMO */
    bool     tsFilter;
    bool     ccFilter;
};

struct dmrStatus {
    bool     synced;
    uint8_t  rxSlot;
    uint8_t  rxColourCode;
    uint32_t rxSrcId;
    uint32_t rxDestId;
    uint8_t  rxCallType;    /* TG/PC/ALL */
    bool     rxCallValid;
    bool     txActive;
};

/* 平台实现；OpMode 通过事件队列非阻塞读取 */
const struct dmrEngine *platform_getDmrEngine(void);
```

平台引擎 `dmrEngine` 至少提供：`start(const dmrConfig*)`、`stop()`、`requestTx(bool, const uint8_t lc[12])`、`popFrame(struct dmrFrame*)`、`getStatus(struct dmrStatus*)`。`requestTx` 的语音数据从 OpMode 的 TX 帧环读取，或由引擎在每 30 ms 调用 OpMode 提供的回调；第一版可简单使用“每时隙由引擎从 TX 队列弹出一帧”。

### 3.2 30 ms 中断/线程方案

**推荐：ISR 最小化 + 高优先级 DMR worker（线程上下文做 SPI 和状态机）**

1. `HR_C6000_DMR_UV3x0.cpp` 注册 EXTI0/1/2（NVIC、SYSCFG、优先级高于普通任务；RTX 已是 `THREAD_PRIO_HIGH`，DMR worker 应同优先级或更高，需实测）。ISR 只做：
   - 读 `EXTI->PR` 清对应位；
   - 置原子事件位（TS/SYS/TX）并记录时间戳；
   - 唤醒 worker（Miosix `Semaphore`/`Thread::wakeup` 或等价 IRQ 安全原语）。
   - **不在 ISR 中做 SPI、不调用 `codec*`、不操作 UI/audio/LED**。
2. worker 被唤醒后：
   - 调 `serviceTimeslot()`（对应 `hrc6000TimeslotInterruptHandler` 中不依赖 UI/audio 的部分）；
   - 调 `serviceSys()`（读 `0x82/0x52/0x51/0x5F`，处理 LC/异常/CC）；
   - 调 `serviceTx()`（读 `trxIsTransmittingDMR`、开 PA）；
   - 另一个 1 ms 周期（线程 `sleepFor(0,1)` 或 Miosix 定时器）跑 `hrc6000Tick()` 等价逻辑，处理 PTT 起始、CC hold、`interruptTimeout`、29 ms TX 结束。
3. 响应预算：TS 中断到 worker 开始 SPI 应 < 1 ms；一帧 AMBE 读（27 B）与 LC 读（12 B）为几十到几百 µs 量级（位操作时钟 6.46 MHz，见 `hwconfig.c` 注释），完整 30 ms 时隙内可完成。若实测位操作 SPI 在中断关闭/线程竞争下超时，再评估“在 ISR 中只做 0x52/0x41 的最小 SPI 写入”作为后备，但必须使用无互斥量的 ISR-safe 驱动，不可默认这样做。
4. 备选：若 Miosix ISR→线程唤醒延迟/可用原语有问题，可让 worker 以 1 ms 周期轮询原子标志；代价是 0–1 ms 抖动。不要用 `pthread_cond_signal` 从 ISR 唤醒（非 ISR-safe）。
5. 线程安全：C6000 SPI 的互斥量由 worker 和 `Cx000_dac` 的 4 ms 音频任务共享。要保证：
   - worker 拿锁时间短、优先于音频任务；Miosix 互斥量若支持优先级继承则启用；
   - 或用专用 DMR 引擎锁（`FastMutex`）保护所有 `C6000` 访问，`Cx000_dac` 也改用它；
   - 绝不在 ISR 里拿锁；绝不让 worker 被 UI 长时间饿死。
6. `rtx` 线程不承担 DMR 时隙服务：`OpMode_DMR::update()` 只非阻塞地取事件/查状态并处理 PTT、配置、audioPath；DMR 收发的 30 ms 节奏由平台 worker 保证。这样 RTX 线程不会被 SPI 阻塞，也不会违反 AGENTS.md 的“进入-做一件事-退出”。

### 3.3 SPI 与 C6000 数据页

- **U_SPI（PE2-5，位操作）**：page 0x01/0x04 配置与状态、page 0x02 LC 读写、page 0x03 的 OpenMusic/DAC 数据。现有 AetherDX 只有这一路。
- **V_SPI（SPI2：PB12 CS，PB13/14/15）**：OpenGD77 的 `SPI1Write/ReadPageRegByteArray(0x03,...)`，用于 **DMR AMBE 27 B**。并行驱动改动已在工作区加入 `c6000_vspi`、pinmap 与 SPI2 初始化；仍需验证 SPI2 时钟/模式和线程安全。**M1 只用 U_SPI 读 LC/状态即可**。
- 不要在 `OpMode_DMR` 或 `radio_UV3x0` 中直接写裸寄存器；所有寄存器值放在 `HR_C6000` 驱动中，并按 AGENTS.md 为来源（OpenGD77 函数/数据手册页）加注释。
- 低层驱动应提供命名 API，而不是暴露 SPI 页/寄存器。工作区已有（需评审/验证）：
  - `readDmrLc(12B)`/`writeDmrLc(12B)`（U_SPI page 0x02）；
  - `readDmrAmbe(27B)`/`writeDmrAmbe(27B)`（V_SPI page 0x03）；
  - `readDmrRxStatus`（`0x51`）、`readDmrCach`（`0x52`）、`readDmrSyncType`（`0x5F`）、`readDmrInterruptFlags`（`0x82`）、`clearDmrInterruptFlags`（`0x83`）、`readDmrSendStartStatus`（`0x84`）、`readDmrSendEndStatus`（`0x86`）、`setDmrInterruptMask` 等；
  - `setDmrColorCode(cc)`；`dmrMode()`。
- 仍需补的语义化 API（供时隙状态机高频调用）：`setRxNextSlot()`（`0x41=0x50`）、`setTxNextSlot()`（`0x41=0x80`）、`setSlotIdle()`（`0x41=0x00`）、`setTxDataType()`（`0x50=0x10/0x08+seq<<4/0x20`）、`startDmrRx()`（`0x40=0xC3`）、`startVocoderEncode()`（`0x21/0x22`）、`setDmrMicGain()` 等；或者把 `writeDmrCfgRegister()` 这类受控方法只开放给 DMR 引擎（不开放给 OpMode）。所有 API 都要明确“线程上下文使用，不可从 ISR 调用”。
- 具体 API 名称/参数由并行驱动子代理定；OpMode/引擎只依赖上述语义。

### 3.4 音频/AMBE 抽象

- 引擎只产出/消费 **DMR 帧**，不包含 AMBE codec：
  - TX：OpMode/`DmrCodec` 每次产出 9 B 块，3 块组成 27 B 帧，放入 TX 环；引擎每 30 ms 从环取一帧写 V_SPI page 0x03；空环时写静音帧占位。
  - RX：引擎把 27 B 帧放入 RX 环；`DmrCodec` 解码为 PCM 后通过 `audioPath` 播放。
- 缓冲建议：
  - 固定容量、无动态分配；SPSC 环（TX/RX 各 ≥ 4 帧 × 27 B，具体按抖动实测）；
  - 帧带 sequence/CRC/slot 元数据；CRC 失败或 `slot` 不匹配可丢帧；
  - 不要复制 OpenGD77 的 `deferredUpdateBuffer`/`wavbuffer_*`/`SILENCE_AUDIO` 全局方案；保留“解码后预缓冲 1 帧避免卡顿”的思想，参数实测。
- 与 AetherDX audioPath 结合：
  - RX：`SOURCE_MCU → SINK_SPK`（`Cx000_dac`）由 codec 线程推 PCM；
  - TX：`SOURCE_MIC → SINK_MCU`（STM32 ADC）由 codec 线程拉 PCM；
  - `DmrCodec` 接口示例：`init()`、`reset()`、`pushAmbe(const uint8_t[27])`、`popPcm(...)`、`pushPcm(...)`、`popAmbe(uint8_t[27])`；实现独立文件/独立分析，不在本阶段引入任何 OpenGD77 AMBE 二进制。
- **未决风险**：AetherDX 当前扬声器路径是 `Cx000_dac` 的 U_SPI “OpenMusic”/DAC FIFO；OpenGD77 DMR 用 C6000 内部 codec + I2S（`0xE0=0xC9`、I2S slave）。两者是否能在 DMR 模式共存必须实机验证；若不兼容，阶段 3 需评估移植 I2S3（PA15/PC10/11/12）或改用其他合法音频输出。RX/TX 音频量纲（8/16 kHz、PCM 格式）在 codec 分析时确定。
- 语音节拍：OpenGD77 一帧 DMR 数据含 3×9 B AMBE，`soundTickRXBuffer` 注释说明一次解码产生 6 个声音缓冲、需预缓冲（`sound.c:468-476`）。DMR codec 线程必须自行做抖动/预缓冲，不把 30 ms 时隙节奏暴露给 audioPath。

### 3.5 RTX/UI 数据交换

- 在 `rtxStatus_t` **末尾追加** DMR 配置/状态字段（不要改动已有字段顺序；因整体 `memcpy`，所有字段初始化路径要一致）：
  - 配置：`dmr_selfId`、`dmr_destId`、`dmr_cc`、`dmr_ts`、`dmr_mode`（DMO/RMO）、`dmr_filter`（TG/PC/RXG/None）、`dmr_privateCalls`；
  - 状态（只读给 UI）：`dmr_rxSrcId`、`dmr_rxDstId`、`dmr_rxCC`、`dmr_rxSlot`、`dmr_rxCallType`、`dmr_rxValid`、`dmr_synced`、`dmr_txActive`。
- `threads.c:85-115` 填配置：从 `state.channel.dmr` 取 CC/TS/contact，从新增 `settings` 取 DMR ID/过滤/私呼；联系人/RXG 查找通过 CPS 索引完成，不往 `pktDesc` 里塞 DMR 字段。
- UI 通过 `rtx_getStatus()` 只读快照显示；`ui_main.c` 的 DMR case 改为显示 TG/PC、SRC、CC/TS；详细联系人名由 UI 线程用 CPS 查表；UI 不调用 radio API。
- 呼叫过滤放在 `OpMode_DMR`（必要时由协议层辅助）：
  - CC/TS 由引擎配置/状态提供；
  - TG/PC 与 `dmrDestinationFilter`、`privateCalls`、RXG 用 `channel_t.dmr.contact_index` + CPS 联系人表；
  - 与 OpenGD77 一样，只对已同步/有效呼叫开放 `rxSquelchOpen` 和显示；首次 LC 旧值/去重延迟在 OpMode/协议层实现。
- `settings` 新字段只追加到结构体末尾；UI 字符串只追加到 `stringsTable_t` 末尾并同步所有语言表；NVM 版本/AB 分区兼容。

### 3.6 许可与归属

- **已记录许可**：2026-12-15 用户向 OpenGD77 维护者确认可复用 MD-UV380 源码，用于自用及开源再发布；记录见 `docs/aetherdx/OpenGD77-DMR解析与抽取方案.md` 顶部。该确认只覆盖 OpenGD77 项目有权许可的代码。
- **OpenGD77 复用文件**（如 `HR-C6000.c`、`trx.c`、`sound.c`、`settings.c`）文件头是 BSD-3-Clause 风格并带“禁止商业用途”条款。必须：
  - 保留完整原版权/许可头；新增文件写 SPDX `GPL-3.0-or-later`，并在注释/文档注明来源路径、函数与许可确认；
  - 不要把原文件简单改写成“OpenRTX 版权”；对“BSD-3+非商业”与 GPL-3.0-or-later 的兼容性/商业用途限制做一次明确法务复核（维护者许可是否覆盖再许可/商业条款）；
  - 不要复制 `firmware/source/dmr_codec/codec_bin.S`、原厂 AMBE donor、`mbelib`、或任何从原厂固件提取的数据/二进制到仓库或预编译固件；
  - 语音提示的 AMBE 数据源同样不能用 OpenGD77 的外部 Flash 数据。
- **MMDVM 派生协议模块**：现有 `openrtx/src/protocols/DMR/` 多为 GPL-2.0-or-later，保留原头与 GPL 文本；`dmrUtils.c` 已重写为 GPL-3.0-or-later，不能换回 GPL-2.0-only 版本。
- 代码来源注释：寄存器值/初始化序列按 AGENTS.md 标注来源（OpenGD77 函数 + 行号或数据手册页/链接）；协议层保持原许可证。

---

## 4. 分阶段实施计划

### 阶段 0：协议/FEC（当前已有）

- 现状：`openrtx/src/protocols/DMR/*` 已存在，`meson.build:1415-1440` 只构建 `dmr_protocol_test`，未加入固件链接。
- 动作：运行 `dmr_protocol_test` 确认通过；保持独立于硬件；后续 LC/EMB 解析直接调用现有 API（`DMRLC_*`、`DMRFullLC_*`、`DMREmbeddedData_*`、`DMRSlotType_*`）。若需参与固件链接，单独提交并确认 flash 增量。

### 阶段 1（最小里程碑）：进入 DMR、30 ms 中断、读 LC、显示呼叫（无 AMBE）

**目标**：UV380 在 DMR 频道能进入数字模式，TS/SYS 中断稳定，C6000 能读 CACH/LC，OpMode/UI 能显示 CC/TS/TG/PC/SRC；不发射或只做接收验证。

**任务**：

1. 引脚与配置（`platform/targets/MD-UV3x0/pinmap.h`、`hwconfig.h/.c`）：
   - 新增命名引脚 `C6000_TS=PC0`、`C6000_SYS=PC1`、`C6000_RF_TX=PC2`（V_SPI 引脚已由并行改动加入，需要评审）。
   - 新增 `CONFIG_DMR`；`hwconfig.c` 添加 `c6000_spi` 事务的线程/锁约束说明，若要 ISR 用 SPI 则新增无锁/专用路径。
2. 驱动（并行子代理 + 本计划）：
   - 低层 `HR_C6000` 的 LC/AMBE/状态 API 工作区已有（`readDmrLc/writeDmrLc`、`readDmrAmbe/writeDmrAmbe`、`readDmrRxStatus/readDmrCach/readDmrSyncType/readDmrInterruptFlags/clearDmrInterruptFlags`、`setDmrColorCode` 等），阶段 1 复用并评审；还需补 `setSlotState`（0x41）、`setTxDataType`（0x50）、`startDmr`（0x40）等语义化 API。全部为线程上下文使用；在文档/注释里标注来源。
   - 新增 `HR_C6000_DMR`（平台引擎）：
     - 注册 EXTI0/1/2；ISR 只清标志、置事件、唤醒 worker；
     - worker 跑 TS/SYS 服务：读取 `0x52/0x5F/0x51/0x82`，CC/TS 同步，超时复位（复用 OpenGD77 的阈值/状态机，不复制其 UI/audio）；
     - `popFrame()`/`getStatus()` 线程安全；M1 只产生 LC/状态事件，不读 AMBE。
3. `radio_UV3x0.cpp`：
   - `OPMODE_DMR` 下启用经过验证的 C6000 DMR 初始化（替代当前注释；并行改动已调整 `dmrMode()`，需先实机确认）；`radio_enableRx()` 增加 DMR RX 启动（`0x40=0xC3`、`0x41=0x50` 等由引擎/驱动负责）；PA 保持关闭。
   - 暂不实现 DMR TX；`radio_enableTx()` 对 DMR 返回/拒绝，避免误发射。
4. `OpMode_DMR` 骨架：`openrtx/include/rtx/OpMode_DMR.hpp`、`openrtx/src/rtx/OpMode_DMR.cpp`：
   - `enable/disable/update/getID/rxSquelchOpen`；`update` 非阻塞，调用 `platform_getDmrEngine()` 的配置/状态/事件接口；
   - 根据 `status->opStatus` 切 RX/OFF；PTT 阶段 2 再开放（M1 强制 TX gate）。
   - `rtx.cpp` 加 `#ifdef CONFIG_DMR` 的 `dmrMode` 与 case；`threads.c` 填 DMR 配置；`rtxStatus_t` 追加字段。
   - `meson.build`：把 `OpMode_DMR.cpp`、平台引擎/EXTI 文件加入 `mduv3x0_src`（不要全局链接）。
5. UI/调试：
   - `ui_main.c` DMR 屏显示 CC/TS/SRC/TG/PC（来自 `rtx_getStatus()`）；无 AMBE 时明确标注“DMR 接收/无语音”或仅显示呼叫信息。
   - 增加只读调试快照（如 `dmr_getStatus()` 或扩展 `rtxStatus_t`）；必要时通过日志/RTT 输出 TS/CC/LC 计数，便于验证。
6. 验证：
   - 逻辑分析仪/示波器：EXTI0 周期约 30 ms；EXTI1/2 行为；
   - 商用 DMR 手台 DMO 发射：能读到 CC、TS、LC 的 SRC/DST，QSO 显示正确；重复帧/旧 LC 不误显示；
   - 无信号/C6000 失步时 200 ms 恢复；FM/M17 回归；不产生载波（PA_EN 始终低，或 M1 不使能 TX）。

**验收**：TS/SYS 中断不丢帧、无长时间关中断；LC 显示与商用机一致；引擎/OpMode 不影响 FM/M17；无 AMBE 依赖；无 V_SPI 依赖（LC 走 U_SPI）。

### 阶段 2：TX 突发/LC、呼叫过滤、UI/CPS 映射

**目标**：DMO 组呼/私呼收发（语音可静音/占位），CC/TS/TG/PC/私呼/RXG 过滤，PTT/Terminator，CPS/UI 基本可用；RMO 可选。

**任务**：

1. 驱动/平台：
   - 使用并行改动已加入的 V_SPI（SPI2/PB12-15）与 `readDmrAmbe`/`writeDmrAmbe`（先评审/实测 SPI2）；TX 模式下由 worker 从 TX 环取 27 B 写 page 0x03；RX 同理读入 RX 环。
   - worker 实现 OpenGD77 TX 状态机：`TX_START_1..5`（LC header、`0x40`、`0x50`）、`TX_1/TX_2`、`TX_END_1..3`、`txSequence` 0..5、Terminator；PTT 释放后 `29 ms` 回调等价定时；TX 期间 `0x41`/`0x50` 的时序必须与 TS 事件一致；始终有超时/看门狗关闭 PA。
   - `radio_UV3x0.cpp` 增加 DMR 快速 PA/RX 接口（不要用 50 ms 的 `radio_enableTx`）：参考 `radioHardwareInterface.c:296-373` 的顺序（`0x30=0xC6`/`0x26`、PA_EN/SEL、LNA）；保护 `txDisable`/`pttDisable`。
   - RMO 唤醒（`0xB8` LC、`0x50=0x30`、600 ms 重试）作为可选子任务；M1/M2 可先只支持 DMO，UI 明示。
2. `OpMode_DMR`：
   - PTT → 调用引擎 `requestTx`，提供 `dmr_selfId`/`dmr_destId`/LC；实现呼叫过滤（CC/TS/TG/PC/RXG/privateCalls/ALL）；`rxSquelchOpen` 基于同步/过滤/CRC；呼叫开始/结束/超时状态。
   - 与引擎的 RX 事件：LC 去重、QSO 阈值（OpenGD77 的 2 个 seq#1，必要时保留）、Terminator、异常退出、丢失同步。
   - audioPath 预留：RX/TX 路径在阶段 3 接 codec；阶段 2 可写静音帧并在 TX LC 中保持合法呼叫。
   - `addPacketRx/Tx` 不用于 DMR 业务；DMR 数据不塞 `pktDesc`。
3. CPS/设置/UI：
   - 追加 `settings` 字段（DMR ID、目标过滤、CC/TS 过滤、私呼、capture timeout、Mic/AGC）；只追加，同步默认值与 NVM 兼容；UI 菜单/联系人/LastHeard/TG/PC/TS/CC 显示；语言字符串只追加并同步所有语言表。
   - `channel_t.dmr` 解析/校验（CC 0-15、TS 1/2、contact index 有效）；CPS 默认 `dmrInfo`；`cps_getDefaultChannel` 补 DMR 校验。
   - `ui_main.c` 的 DMR 页面与 `ui.c` 模式切换接入；联系人查表用 CPS 索引；不在 UI 直接调 radio API。
4. 防误发/安全：
   - TX 前确认 CC/TS/LC/PA 时序；`txDisable` 或未知模式强制关 PA；异常/超时发 Terminator 并关 PA；`hrc.interruptTimeout` 等价恢复。
5. 验证：
   - 商用 DMR 手台 DMO：组呼显示/私呼接听/拒绝/收发切换/时隙/CC 过滤/RXG；
   - 用静音/占位 AMBE 验证另一台设备能识别呼叫、LC、Terminator、无持续载波；
   - PTT 释放/切换/掉电时无残留发射；FM/M17 回归。

**验收**：DMO 呼叫建立/结束与 30 ms 对齐；不出现 RTX/UI 卡死；LC/过滤/超时单测；硬件 PTT 电流/PA 时序安全。

### 阶段 3：AMBE codec 抽象（独立分析）

- 定义 `DmrCodec` 接口与合法 AMBE 来源（授权 SDK/硬件/其他合法方案）；**不得**使用 OpenGD77 codec 二进制或 donor 数据。
- 实现 RX 27 B → 3×9 B → PCM、TX PCM → 3×9 B → 27 B；抖动缓冲/预缓冲/丢帧/坏 CRC 处理；与 audioPath/Cx000 DAC 或 I2S 路径对接（先解决阶段 1 的音频路径验证）。
- 与商用 DMR 设备验语音互通、延迟、CPU/RAM；许可证/专利复核（最高风险）。

### 阶段 4：扩展（可选）

- Talker Alias/GPS/EMB 解析（`DMREmbeddedData`）、短信/短数据（OpenGD77 当前快照无 SMS，需按 ETSI 另行设计）、语音提示；RMO 完整支持；测试覆盖与文档。

---

## 5. 可复用 / 必须改写清单

| OpenGD77 内容 | 处理 | 说明 |
| --- | --- | --- |
| `HRC6000Init`/`HR-C6000` 初始化寄存器序列、`SetDMR`/`InitDigitalDmrRx` | **适配复用** | 保留版权头；用 AetherDX named API 封装；补数据手册/OpenGD77 来源注释；需验证 UV380 |
| TS/SYS/TX 状态机逻辑（`slotState`、TC 同步、CC 探测、TX 序列、RMO 唤醒） | **复用逻辑、重写实现** | 移到平台 worker；不能照搬 ISR/FreeRTOS/全局 UI |
| LC 读写与 `hrc6000HandleLCData` | **复用逻辑** | LC page 0x02 经 U_SPI；去重/延迟/QSO 阈值保留；UI 通知改写为事件 |
| TG/PC/RXG/私呼/CC/TS 过滤 | **复用逻辑到 OpMode** | 用 AetherDX CPS/contacts；不要 `currentRxGroupData` 全局 |
| `hrc6000SendPcOrTgLCHeader`、TA 发送 | **复用逻辑** | LC 12 B 构造；TA 阶段 4；TX 时按 `0x50` 类型写 |
| `SPI0*`/`SPI1*` page 函数 | **已由并行驱动 API 封装（已编译，未上机）** | AetherDX 互斥/位操作 SPI；V_SPI 已加入但需验证；ISR 不可拿锁 |
| `trx.c` PTT/DMO-RMO/CC/TS/DMR ID | **重写/适配** | 改用 `rtxStatus`/OpMode/radio；DMO 先做 |
| `radioHardwareInterface.c` DMR `radioSetTx`/`radioFastTx` | **适配** | 加 DMR 快速 PA/RX 路径，复用 AT1846S/C6000 时序；不要 50 ms 的 AetherDX 旧路径 |
| `sound.c`/`codec*`/I2S/wavbuffer | **抽象替换** | `DmrCodec` + audioPath + 固定帧环；`SILENCE_AUDIO` 只是占位帧，不要复制 codec 数据 |
| `settings`/`codeplug`/`uiUtilities`/voicePrompts | **重写/映射** | 追加 AetherDX settings 字段；UI 用 `rtx_getStatus` 和 CPS；不移植 OpenGD77 全局 UI |
| `settingsUsbMode == HOTSPOT`、`hotspot*`、`deferredUpdateBuffer` 热点通路 | **删除/不移植** | 普通 DMR 不含热点 |
| `codec_bin.S`、`dmr_codec` 二进制、原厂固件段 | **禁止** | 仅可讨论合法 AMBE 方案；不得进入本仓库 |
| `dmrUtils.c`（GPL-2.0-only） | **已重写** | 保持 AetherDX 的 GPL-3.0-or-later 实现 |
| DMR protocol/FEC 模块 | **已抽取** | GPL-2.0-or-later；保留头/版权；当前仅测试链接 |

---

## 6. 风险清单

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| **ISR/线程并发**：OpenGD77 ISR 内 SPI/音频/UI；AetherDX SPI 有互斥锁 | 死锁/丢时隙/看门狗 | 严格 ISR 最小化 + worker；ISR 不拿锁；线程安全队列；专门的 C6000 锁/优先级；实测 |
| **30 ms 时序**：DMR worker 被 UI/音频/RTX 任务抢占；`Cx000_dac` 每 4 ms 也用 C6000 U_SPI | 丢 TS/CC 失锁/爆音 | worker 高优先级、短临界区；测量 ISR→SPI 延迟；必要时专用 SPI 仲裁或 DAC 任务降优先级；保留 1 ms 轮询后备 |
| **V_SPI 已加入但未验证**：SPI2/PB12-15、5.25 MHz、CPOL；驱动改动已编译、未上机 | SPI 读不到 AMBE/时序错误 | 评审 `c6000_vspi`/SPI2 初始化；逻辑分析仪/回环验证；阶段 1 不依赖它；阶段 2 前实测 |
| **寄存器序列未实机验证**：并行改动已将 `dmrMode()` 对齐 `0x10=0x6E/0x40=0xC3/0x5F=0xF0` | 芯片不进 DMR/异常发射 | 逐条对照数据手册与 OpenGD77；先只收后发；用频谱/电流验证 |
| **音频路径冲突**：AetherDX 用 U_SPI page 0x03 OpenMusic/DAC；DMR 用 page 0x03 AMBE（V_SPI）+ I2S | 无声/破音/寄存器冲突 | 阶段 1 规避；阶段 3 前实机验证 Cx000 DAC 在 DMR 模式，必要时移植 I2S3（PA15/PC10-12） |
| **音频/AMBE 节拍**：DMR 30 ms 突发 vs 20 ms AMBE 帧 | 卡顿/延迟/溢出 | 独立 `DmrCodec` 线程、固定环、预缓冲/丢帧策略；实测延迟 |
| **RTX/UI 数据竞争**：`rtxStatus_t` 整体 memcpy；UI 40 Hz 读 | 撕裂/旧数据 | DMR 字段追加并初始化；worker 不直接写 UI 对象；事件队列/原子快照；不要让 worker 调 UI |
| **Flash/RAM**：DMR 状态、缓冲、协议模块、AMBE 实现 | UV380 64 KB CCM/128 KB RAM 约束 | 小字段追加；固定小缓冲；阶段 1 不链接 codec；检查 map；避免全局大数组 |
| **许可/商业条款**：BSD-3 + no-commercial；GPL-3.0-or-later；MMDVM GPL-2.0 | 发布/合规 | 保留全部头与版权；维护者许可书面记录；法务复核；不发布 AMBE 二进制 |
| **误发射/PA 安全**：TX 状态机异常、Terminator 丢失 | 长期载波/干扰 | `txDisable`/`pttDisable`；PA 强制门控；超时自动关 PA；M1 禁止 TX；阶段 2 测异常路径 |
| **CPS/settings 兼容**：追加字段/字符串 | NVM 损坏/UI 崩溃 | 结构体/字符串只追加；AB 分区/版本迁移；所有语言表同步 |
| **DMO/RMO 范围**：RMO 需中继唤醒、异频/双工、回声处理 | 功能不完整/风险 | 先 DMO 验收，RMO 独立子阶段并在 UI 明示支持状态；不伪装 |

---

## 7. 下一步（建议执行顺序）

1. **冻结接口**：评审并行改动已有 API（`readDmrLc/writeDmrLc`、`readDmrAmbe/writeDmrAmbe`、`readDmrRxStatus/readDmrCach/readDmrSyncType/readDmrInterruptFlags/clearDmrInterruptFlags`、`setDmrColorCode` 等）并补齐 `0x41/0x50/0x40/0x21/0x22` 语义化 API（§3.3）；确认不拿锁/线程上下文约束、V_SPI、状态位读取与 `0x83` 清除。
2. **M1 平台**：加 PC0/1/2 EXTI + `HR_C6000_DMR` worker 骨架（先只读 0x52/0x51/0x5F/0x82 与 page 0x02 LC）；逻辑分析仪确认 30 ms/中断/唤醒延迟。
3. **M1 RTX**：`OpMode_DMR` 骨架 + `rtx.cpp` 注册 + `rtxStatus_t` 字段 + UI 显示；M1 中 TX 强制禁止。
4. **M1 验证**：商用 DMO 手台发射，核对 LC/SRC/DST/CC/TS；C6000 失步恢复；FM/M17 回归。
5. **M2**：验证 V_SPI/SPI2、TX 状态机、快速 PA、过滤、CPS/设置/UI；先静音 AMBE 验证 LC/突发/Terminator。
6. **阶段 3 单独启动**：合法 AMBE 方案评审与 `DmrCodec` 设计；在此之前不引入任何 codec 二进制。

---

## 8. 关键证据索引

- OpenGD77 普通 DMR 主逻辑：`OpenGD77/application/source/hardware/HR-C6000.c`（`:361-434` 初始化；`:669-782` LC；`:1271-1453` SYS；`:1483-1973` TS 状态机；`:2015-2131` 数字初始化；`:2240-2614` 1 ms Tick；`:2857-2875` `SetDMR`）。
- OpenGD77 UV380 EXTI：`OpenGD77/Core/Src/stm32f4xx_it.c:363-385`、`OpenGD77/Core/Inc/main.h:121-129`。
- OpenGD77 SPI 数据页：`OpenGD77/application/source/interfaces/spi.c:53-330`（SPI0 page 0x02/0x04，SPI1 page 0x03）；`OpenGD77/Core/Src/main.c` 的 SPI2 与 `V_SPI_CS`（PB12）/PB13-15。
- OpenGD77 PA/AT1846S DMR：`source/hardware/radioHardwareInterface.c:296-373`；`source/functions/trx.c:643-799`。
- AetherDX RTX：`openrtx/src/rtx/rtx.cpp:97-207`、`openrtx/include/rtx/OpMode.hpp`、`openrtx/src/core/threads.c:85-125,186-244`、`openrtx/src/rtx/OpMode_M17.cpp`。
- AetherDX 平台：`platform/drivers/baseband/radio_UV3x0.cpp:103-107,145-289`、`platform/drivers/baseband/HR_C6000_UV3x0.cpp`（工作区 `dmrMode()` 已对齐 OpenGD77）、`platform/drivers/baseband/HR_C6000.h`（工作区新增 `readDmr*`/`writeDmr*`/`setDmrColorCode` 等 API）、`platform/targets/MD-UV3x0/hwconfig.c`（工作区新增 `c6000_vspi`）、`platform/targets/MD-UV3x0/pinmap.h`（工作区新增 `V_SPI_*`）、`platform/targets/MD-UV3x0/platform.c`（工作区新增 SPI2 初始化）、`platform/drivers/audio/Cx000_dac.cpp`、`platform/drivers/audio/audio_MDx.cpp`。**这些改动已加入并编译通过（尚未上机验证），详见当前 HEAD。**
- AetherDX 协议/构建：`openrtx/src/protocols/DMR/README.md`、`meson.build:1415-1440`。
- 许可记录：`docs/aetherdx/OpenGD77-DMR解析与抽取方案.md` 顶部（2026-12-15）。

---

**本文件的结论是建议与计划，不构成已实现功能。** 在实机验证 C6000 DMR 初始化、EXTI/worker 时序、PA 切换和音频路径之前，不应开启 DMR 发射。
