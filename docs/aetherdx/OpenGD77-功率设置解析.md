<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenGD77 发射功率设置机制解析与 AetherDX（TYT MD-UV380）移植建议

> 面向 AetherDX / OpenRTX 的只读参考分析。
>
> - 参考仓库：`D:\tyt uv380\opengd77-ref\OpenGD77``main` 分支，commit `b843c1f`。
> - 目标工作区：`D:\tyt uv380\openrtx\OpenRTX`，分析时 HEAD `29cfc894`（2026-12-15）。
> - 分析方式：静态阅读源码、用户指南和芯片校准数据布局；**未编译、未运行、未改参考仓库源码、未改 AetherDX 代码、未提交 git**。
> - 重要前提：OpenGD77 支持 Radioddity GD-77 / GD-77S、Baofeng DM-1801、RD-5R，主控是 NXP MK22，RF 芯片是 AT1846S，DMR 基带是 HR-C6000；**它不是 UV380 固件**（`README.md:1-9`）。其功率数值、校准表和 PA 驱动表不能当成 UV380 的实测结论。
> - 路径约定：`firmware/...`、`docs/...`、`README.md` 等是 OpenGD77 参考仓库内相对路径；`openrtx/...`、`platform/...` 是 AetherDX 工作区内相对路径。行号以本次分析快照为准。
> - 本文只做行为与算法层面的提炼，不复制 OpenGD77 源码；许可证见第 6 节。

<a id="tldr"></a>
## 0. 结论速览

| # | 结论 | 关键依据 |
|---|---|---|
| 1 | OpenGD77 的“细分”功率是 **10 个 UI 档位**：`50mW / 250mW / 500mW / 750mW / 1W / 2W / 3W / 4W / 5W / +W-`。没有 20mW、100mW、1.5W；`+W-` 不是标定瓦数，而是直接使用“User Power”里的原始 PA DAC 值。 | `firmware/include/user_interface/uiGlobals.h:83`、`firmware/source/user_interface/uiGlobals.c:28-29`、`firmware/source/user_interface/menuOptions.c:207-210`、`firmware/source/functions/trx.c:957-990` |
| 2 | 每信道功率用 `libreDMR_Power`：`0 = 跟随 Master`，`1..10` 依次映射到上述 10 个档位。固件里没有“每区域功率”字段，也没有独立的 VFO 功率；VFO 强制跟随 Master，改 VFO 功率就是改 Master。 | `firmware/include/functions/codeplug.h:111-145`、`firmware/source/user_interface/menuChannelDetails.c:363-380`、`firmware/source/user_interface/uiVFOMode.c:85-86,2316-2319` |
| 3 | Master 功率 `txPowerLevel`（0..8，长按组合键可到 9）和 `userPower`（0..4100 的原始 DAC 值）都是设备持久化设置；每信道功率和 VFO 功率记录在 codeplug 中。 | `firmware/include/functions/settings.h:58-106`、`firmware/source/functions/settings.c:217-224`、`firmware/source/functions/codeplug.c:451-475`、`firmware/source/user_interface/menuChannelDetails.c:1205-1222` |
| 4 | 功率控制链是：**档位 → 每频点 lowPower/highPower 端点 → 平台分数表 → 12 位 DAC 值 → PA 驱动**；AT1846S 的 `0x0A[14:11]` 只写入按波段标定的 PA 驱动位，不随档位变化；HR-C6000 只负责调制/频偏，不负责输出功率。 | `firmware/source/functions/trx.c:725-735,809-841,890-924,933-991`、`firmware/source/functions/calibration.c:39-43,305-328` |
| 5 | OpenGD77 **没有实时输出功率、PA 电流或前向功率检测，也没有软件闭环**；ADC 只采电池、VOX 和 MCU 内部温度，温度只参与显示。电池电压只做告警/关机，不随电压降额；温度不参与功率控制；“band limits”只限制频率，不限制功率。 | `firmware/source/interfaces/adc.c:96-125,132-143`、`firmware/source/interfaces/wdog.c:72-99`、`firmware/source/main.c:985-1045`、`firmware/source/user_interface/menuRadioInfos.c:26-27,305-365` |
| 6 | AetherDX 当前 `channel.power`/`rtxStatus.txPower` 已经是 `uint32_t` 毫瓦，但 UI、CPS 和驱动都只把它收窄成 3 档：1W / 2.5W / 5W。驱动再把 1..5W 线性插值到 `txpwr_lo`/`txpwr_hi` 两个 8 位 APC 端点，低于 1W 直接钳位，高于 5W 也钳位。 | `openrtx/include/core/cps.h:234`、`openrtx/include/rtx/rtx.h:33`、`openrtx/src/ui/default/ui.c:1188-1203`、`platform/drivers/CPS/cps_io_native_MDUV3x0.c:51-62`、`platform/drivers/baseband/radio_UV3x0.cpp:185-203` |
| 7 | 建议首版 UV380 档位：**1.0 / 1.5 / 2.0 / 2.5 / 3.0 / 3.5 / 4.0 / 4.5 / 5.0 W**，仍以 `channel.power` 的 mW 值作为唯一真值，不改 CPS、不改 `channel_t`、不加新持久化字段。低于 1W 的档位（0.25/0.5/0.75W）必须先在 UV380 上实测后再开放；**GD77 的 `fractionalPowers` 不能直接沿用**；`+W-`/5W+ 与超 5W 输出不要移植。 | 本文第 5 节 |

**给实现者的最短回答：**

1. **UV380 先上 1.0–5.0W、0.5W 步进的 9 档**，完全落在现有工厂校准端点内，风险最低。
2. **低于 1W 的 `fractionalPowers` 不可照搬**。它是 GD77/DM-1801/RD-5R 不同 PA 链的经验修正表，连这三个平台之间都不同，部分还明确标注“未校准”；UV380 的 PA、DAC 比例和校准端点都不同。需要 UV380 自己测量，不能用 GD77 数字。
3. **AetherDX 最小实现路径**：公共层加一个 mW 档位表和“上一档/下一档”辅助函数；只改 UI 宏菜单循环、顶栏/语音显示；驱动沿用现有 `1..5W` 线性映射和 8 位 APC 端点；不动 `channel_t`、`settings_t` 和厂商校准区。VFO 自动持久化；记忆信道的细档值在切换信道后会回到 CPS 值，这一点要在 UI 或文档中说明。
4. **不要移植 `+W-`（level 9/User Power 原始 DAC）**。它绕过功率校准，可输出超过 5W，OpenGD77 自己也把 5W++ 定位为应急档。
5. OpenGD77 没有实时功率检测/闭环，所以“热保护/电池降额”不能从它那里复制算法；UV380/AetherDX 目前也没有 PA 温度或 PA 电流采样，只能做开环的策略限制（上限、低压降额、发射时长/占空比）并注明限制。

---

## 1. OpenGD77 的功率入口

### 1.1 入口总表

| 入口 | 代码位置 | 作用域/持久化 | 说明 |
|---|---|---|---|
| Master 功率 `txPowerLevel` | `firmware/include/functions/settings.h:72`；默认值 `firmware/source/functions/settings.c:217-222` | 设备设置，存 EEPROM（`settings.c:29-30,57-78`） | 0..8；长按组合键可到 9。初始默认 1W，GD-77S 默认 750mW。没有单独的“Master Power”菜单项，靠组合键调整。 |
| 每信道功率 `libreDMR_Power` | `firmware/include/functions/codeplug.h:117`；读取/保存 `firmware/source/functions/codeplug.c:451-475,499-514` | Codeplug 信道记录 | 0 = 跟随 Master；1..10 = 10 个档位。信道详情可改，Function+Green 才写回 codeplug。 |
| Options 菜单 “User Power” | `firmware/source/user_interface/menuOptions.c:30-39,207-210,469-479,587-597`；字段 `settings.h:70` | 设备设置 EEPROM | 原始 PA DAC 值 0..4100，默认 4100（`settings.c:224`）；按一次 ±100，按 SK2 时 ±10。只在 `txPowerLevel == 9` 或每信道值 10 时被使用。 |
| VFO 功率 | `firmware/source/user_interface/uiVFOMode.c:85-86,2316-2319`；`menuChannelDetails.c:365-368` | 跟随 Master；VFO 记录本身在 codeplug 中 | VFO 进入时强制 `libreDMR_Power = 0`；信道详情对 VFO 的 Ch Power 显示 N/A；改 VFO 功率实际改 Master，并影响所有使用 Master 的信道。 |
| 每区域功率 | 无 | 无 | `struct_codeplugZone_t` 只有名称和信道列表（`codeplug.h:102-109`），没有功率字段。 |
| 长按快捷键 | `firmware/source/user_interface/uiChannelMode.c:1007-1026`；`uiVFOMode.c:1099-1118` | 运行时改变当前信道或 Master | SK2（蓝键）+ 右键长按：允许进入 `5W+`（level 9）。短按 SK2+右键只到 5W。要进 `+W-`，通常先到 5W 再长按。GD-77S 的 Power UI 模式则每次 `increasePowerLevel(true)`（`uiChannelMode.c:2706-2708`）。 |
| 信道详情功率项 | `firmware/source/user_interface/menuChannelDetails.c:363-380,829-835,987-993` | 当前信道 | 显示 “From Master” 或档位文本；范围 0..10（含 +W-），VFO 不可编辑。 |
| Hotspot/MMDVM 功率 | `firmware/source/hotspot/uiHotspot.c:423-434,1766-1782` | Hotspot 会话，临时 | 从 MMDVM 的 RFLevel 映射到 0..8 档（不是 9）；100%（255）时忽略并回落到当前设置。文档映射表在 `docs/OpenGD77_User_Guide_CN.md:1179-1189`。 |
| 顶栏/语音提示 | `firmware/source/user_interface/uiUtilities.c:1324-1325,1454-1456,1789-1820` | 显示 | 顶栏显示档位标签；每信道功率用粗体标记；等级 9 语音说 “User Power”。 |

### 1.2 Master 功率 `txPowerLevel`

- 字段：`struct settingsStruct_t` 的 `uint8_t txPowerLevel`，紧随 `userPower`（`firmware/include/functions/settings.h:70-72`）。
- 默认值：普通机型 4（1W），GD-77S 为 3（750mW）（`firmware/source/functions/settings.c:217-222`）。注释直接写明 `3:750  2:500  1:250`。
- 入口：没有设置菜单项，只有醒目快捷键 `increasePowerLevel()` / `decreasePowerLevel()`（`firmware/source/user_interface/uiUtilities.c:1683-1737`）；调用点包括信道模式、VFO 模式、GD-77S Power 模式。
- 范围：`MAX_POWER_SETTING_NUM = 9`（`firmware/include/user_interface/uiGlobals.h:83`），即普通档位 0..8；`increasePowerLevel(true)` 才允许 9。
- 运行时缓存：`trxSetPowerFromLevel()` 只保存静态 `txPowerLevel`（`trx.c:928-931`）；实际 DAC 值在 `trxSetTX()` 发现频率或功率变化时计算（`trx.c:725-735`）。
- 持久化：`nonVolatileSettings` 写入 EEPROM 基址 `0x6000`（`settings.c:29,57-78`）。

### 1.3 每信道功率 `libreDMR_Power`

- 结构字段：`struct_codeplugChannel_t` 的 `uint8_t libreDMR_Power`（`firmware/include/functions/codeplug.h:111-145`）。它位于 `chMode` 之后，按声明顺序是 56 字节记录中的第 25 字节（0 起）；固件读 56 字节，另有一个不写入 codeplug 的运行时标志 `NOT_IN_CODEPLUG_flag`（`codeplug.h:45,144`、`codeplug.c:451-475`）。
- 0 表示 Master。实际应用在 `trxSetFrequency()`：

  ```c
  // firmware/source/functions/trx.c:595-602（行为说明，非逐字复制）
  if (currentChannelData->libreDMR_Power != 0)
      txPowerLevel = currentChannelData->libreDMR_Power - 1;
  else
      txPowerLevel = nonVolatileSettings.txPowerLevel;
  ```

- 可写范围：
  - 信道详情：`0..10`（判断 `< MAX_POWER_SETTING_NUM + CODEPLUG_MIN_PER_CHANNEL_POWER`，即 `< 10`；`menuChannelDetails.c:829-835`），所以 +W- 也可作为每信道持久值。
  - 快捷键临时调整：无长按最多到值 9（5W）；长按可到值 10（+W-）（`uiUtilities.c:1687-1704`）。
- 保存条件：在信道详情按 **Function+Green**（`menuChannelDetails.c:1205-1222`），普通 Green 不写 codeplug；普通功率快捷键的改动是临时的，切换信道会丢失（用户指南 `docs/OpenGD77_User_Guide.md:346-352`）。
- 注意：固件未对 `libreDMR_Power` 做上限校验就用作 `POWER_LEVELS[value-1]` 下标；AetherDX 自己实现时必须校验 0..10。

### 1.4 “User Power” 与 `+W-`

- 默认 4100，注释是“max DAC 4095，4100 只是让数字好看”（`settings.c:224`）；UI 允许 0..4100，最终在 `trxUpdate_PA_DAC_Drive()` 里钳到 `MAX_PA_DAC_VALUE = 4095`（`trx.c:987-990`、`calibration.c:26`）。
- 它不是“用户设定的瓦数”，而是 **PA DAC 原始驱动值**；同一个值在不同波段、不同机器上的实际瓦数不同（`docs/OpenGD77_User_Guide.md:1126-1134`）。
- `txPowerLevel == 9` 或每信道值 10 时直接使用该值（`trx.c:979-981`）。`+W-` 只是菜单显示标签（`uiGlobals.c:28-29`），中文文档写作 5W++。
- Hotspot 不开放 +W-：MMDVM 映射只到 0..8（`uiHotspot.c:423-434,1766-1782`、`docs/OpenGD77_User_Guide.md:1611-1621`）。

### 1.5 快捷键与用户提示

- 信道模式：`SK2 + RIGHT` 短按 → 加一档（无 +W-）；`SK2 + RIGHT` 长按 → 允许 +W-（`uiChannelMode.c:1007-1026`）。`SK2 + LEFT` → 减一档（`uiChannelMode.c:1077-1090`）。VFO 同理（`uiVFOMode.c:1099-1118,1172-1185`）。
- 顶栏：`POWER_LEVELS[level] + POWER_LEVEL_UNITS[level]`；每信道覆盖用粗体（`uiUtilities.c:1324-1325,1454-1456`）。
- 语音：普通档位播报 mW/W 文本；level 9 播报 “User Power”（`uiUtilities.c:1789-1820`）。
- 每信道 +W- 的语音用 “User Power”（`menuChannelDetails.c:445-468`）。

### 1.6 VFO 与 Zone

- VFO 在 UI 层被强制设为 Master：`currentChannelData->libreDMR_Power = 0x00`（`uiVFOMode.c:86,2319`）。VFO 的 Ch Power 项显示 N/A（`menuChannelDetails.c:365-368`）。因此没有“VFO A 一个功率、VFO B 另一个功率”。
- Zone 没有功率字段（`codeplug.h:102-109`）。
- 用户指南说明：在默认（Master）信道，增减功率会改 Master，并同时影响所有 Master 信道和两个 VFO；在自定义信道，增减是临时覆盖，不写 codeplug（`docs/OpenGD77_User_Guide.md:343-356`）。

### 1.7 Hotspot 情况

- MMDVMHost 的 RFLevel → 内部档位：
  - `rf_power < 50`：`rf_power / 12`（0..4 档，对应 50mW..1W 附近）
  - `rf_power >= 50`：`(rf_power / 50) + 3`（4..8 档）
- 代码见 `uiHotspot.c:423-434`；取值范围是 0..8，不包含 +W-。`rf_power == 255` 表示对端默认 100%，固件忽略并回落到 Master（`uiHotspot.c:1766-1782`）。
- 这是 **设定值映射**，不是对输出功率的测量。

### 1.8 CPS / Codeplug 功率字段

- 本仓库不包含完整的 OpenGD77 CPS 桌面端源码；CPS 相关代码主要在外部仓库。当前仓库里可确认的是固件从 codeplug 信道记录直接读取 `libreDMR_Power`，没有额外解析或语义转换。
- 因此，这个字节就是 CPS 侧“Ch Power”的落盘字段：`0 = Master`，`1..10 = 档位 0..9`。默认信道为 0（Master）；CPS 可设置自定义档位（用户指南 `docs/OpenGD77_User_Guide.md:1452-1458`）。
- AetherDX 的 UV380 原生 codeplug 是另一套布局：`mduv3x0Channel_t` 的 `power` 只有 **2 bit**（`platform/drivers/CPS/cps_data_MDUV3x0.h:92-94`），且 AetherDX 只读不写 UV380 原生 codeplug（`platform/drivers/CPS/cps_io_native_MDUV3x0.c` 只有 `cps_read*`）。**不能在 UV380 原生 CPS 字段里塞进 10 档。**

---

## 2. 档位取值与粒度

### 2.1 10 个 UI 档位

`MAX_POWER_SETTING_NUM` 是 9 个普通档位，不是 10；加上第 10 个 `+W-` 才是完整 UI 档位表。

| 档位索引 | UI 文本 | UI 单位 | 全局 `txPowerLevel` | 每信道 `libreDMR_Power` | 实际 DAC 计算（`trxUpdate_PA_DAC_Drive`） |
|---:|---|---|---:|---:|---|
| 0 | 50 | mW | 0 | 1 | `lowPower * fractional[band][0]` |
| 1 | 250 | mW | 1 | 2 | `lowPower * fractional[band][1]` |
| 2 | 500 | mW | 2 | 3 | `lowPower * fractional[band][2]` |
| 3 | 750 | mW | 3 | 4 | `lowPower * fractional[band][3]` |
| 4 | 1 | W | 4 | 5 | `lowPower`（1W 端点） |
| 5 | 2 | W | 5 | 6 | `lowPower + (5-3)*stepPerWatt*fractional[band][4]` |
| 6 | 3 | W | 6 | 7 | 同上，`*fractional[band][5]` |
| 7 | 4 | W | 7 | 8 | 同上，`*fractional[band][6]` |
| 8 | 5 | W | 8 | 9 | `highPower`（5W 端点） |
| — | `+W-` | — | 9（长按） | 10（信道详情可存） | `nonVolatileSettings.userPower`，最终钳到 4095 |

依据：`firmware/source/user_interface/uiGlobals.c:28-29`、`uiGlobals.h:83`、`firmware/source/functions/trx.c:957-990`。

- 没有 20mW、100mW、1.5W；最低是 50mW，最高标称 5W，然后是无标定的 +W-。
- 1W 档不是插值来的，直接使用 `lowPower`；5W 档直接使用 `highPower`。中间档位是算法插值，不是独立校准点。
- `fractionalPowers` 是**平台相关**的：GD-77/GD-77S、DM-1801、RD-5R 各自一张表（`trx.c:936-955`）；DM-1801/RD-5R 的注释明确写着部分值 “HAVE NOT BEEN CALIBRATED”。

### 2.2 是否区分 VHF / UHF

是，且至少有三个层面：

1. **校准端点**：`calibrationGetPowerForFrequency()` 根据 `trxCurrentBand[TRX_TX_FREQ_BAND]` 选 UHF 或 VHF 表（`calibration.c:311-322`）。VHF 8 个 5MHz 槽（限制 0..7），UHF 16 个槽（0..15）。
2. **分数表**：`fractionalPowers[3][7]` 的第一维是 VHF / 220MHz / UHF（`trx.c:938-953`）。220MHz 在功率校准上仍用 VHF 表（因为只有两张校准表），但分数表单独有 220 列。
3. **实际输出**：同一个 DAC/档位，VHF 和 UHF 的瓦数不同。用户指南明确说，同一个 PA drive 值 VHF 输出远高于 UHF（`docs/OpenGD77_User_Guide.md:1130-1132`）；+W- 的示例也给出 70cm 约 5.5W、2m 约 7W（`docs/OpenGD77_User_Guide_CN.md:296-298`）。

### 2.3 平台与档位说明

- GD-77S 默认 750mW，但档位表仍是同一套（`settings.c:217-222`）。
- `MAX_POWER_SETTING_NUM` 只定义普通档位数；`POWER_LEVELS[]` 有 10 项，包含 `+W-`。
- `POWER_LEVELS` / `POWER_LEVEL_UNITS` 是 UI 文案，不参与校准。

---

## 3. 硬件控制链、校准与安全限制

### 3.1 OpenGD77 功率通路（ASCII 参考）

```text
                         ┌──────────────────────────────┐
                         │ Master: txPowerLevel 0..9    │
                         │ Channel: libreDMR_Power 0..10│
                         └──────────────┬───────────────┘
                                        │ 0 = Master；否则 -1
                                        v
                         trxSetFrequency() / trxSetPowerFromLevel()
                                        │
                                        v
                         txPowerLevel (static int)
                                        │ trxSetTX() 发现频率/功率变化
                                        v
             calibrationGetPowerForFrequency(txFrequency)
             ├─ UHF: CalibrationBandUHF, 400MHz + 5MHz*slot (0..15)
             └─ VHF/220: CalibrationBandVHF, 134MHz + 5MHz*slot (0..7)
                    │  Flash 0xF000 的 PowerSettings[16][2]
                    │  [0] = lowPower(1W)  [1] = highPower(5W)
                    │  8bit * 4095 / 255 → 0..4095
                    v
             lowPower / highPower  (12-bit PA DAC 端点)
                    │
                    │  trxUpdate_PA_DAC_Drive()
                    │  档位 0..3: lowPower * fractional[band][0..3]
                    │  档位 4:    lowPower
                    │  档位 5..7: lowPower + (level-3)*step*fractional[band][level-1]
                    │  档位 8:    highPower
                    │  档位 9:    userPower（原始值，最后钳到 4095）
                    v
             txDACDrivePower (0..4095)
                    │
                    ├──────────────> DAC0 (MK22, 12-bit) ──> PA 驱动/APC
                    │
                    ├──────────────> AT1846S reg 0x0A[14:11] = padrv_ibit
                    │                 按 VHF/UHF 校准，不随档位变化
                    │
                    └──────────────> GPIO VHF/UHF_TX_amp_power 使能对应波段 PA

             HR-C6000：DMR 调制/频偏/Two-point 校准
                       （reg 0x37 / 0x04 / 0x46 / 0x47 / 0x48）
                       不参与输出功率设定
```

### 3.2 校准表

`firmware/source/functions/calibration.c:28-48` 的 `CalibrationBandData_t` 中有：

```text
PowerSettings[16][2]
  [slot][0] = lowPower   (约 1W 的 PA 驱动)
  [slot][1] = highPower  (约 5W 的 PA 驱动)

注释：
  UHF 400..475MHz，5MHz 步进，16 槽
  VHF 136MHz，140..165MHz 每 5MHz，172MHz，8 槽
```

实现上的实际索引（`calibration.c:305-328`）：

- UHF：`slot = (freq - RADIO_HARDWARE_FREQUENCY_BANDS[UHF].calTableMinFreq) / 500000`，`limit = 15`。
- VHF：`slot = (freq - RADIO_HARDWARE_FREQUENCY_BANDS[VHF].calTableMinFreq) / 500000`，`limit = 7`。
- 地址：`RADIO_HARDWARE_FREQUENCY_BANDS` 中 `calTableMinFreq` 分别为 VHF 134MHz、UHF 400MHz（`trx.c:47-63`）。
- **不按频率插值**：直接按 5MHz 槽取端点；越界只做 `CLAMP`。注释中的 136MHz/172MHz 和代码的 134MHz 基准并不完全一致，这是原项目的遗留不一致，不应作为 UV380 的布局依据。
- 8 位校准值转 12 位 DAC：`lowPower = byte * 4095 / 255`，`highPower = byte * 4095 / 255`（整数除法截断）。`lowPower`/`highPower` 类型是 `uint32_t`（`calibration.h:68-72`）。
- 220MHz 没有单独的功率校准表，`trxCurrentBand == 220MHz` 时仍使用 VHF 校准端点，但分数表有 220 列。
- 每个信道的功率只在这两个端点之间做算法映射；**50/250/500/750mW 没有独立校准点**。

### 3.3 档位到 DAC 的映射

`trx.c:933-991` 的实际行为：

| 档位 | 计算 |
|---:|---|
| 0..3 | `lowPower * fractionalPowers[band][level]` |
| 4（1W） | `lowPower` |
| 5..7（2/3/4W） | `stepPerWatt = (highPower - lowPower) / 4`；`lowPower + ((level - 3) * stepPerWatt) * fractionalPowers[band][level - 1]` |
| 8（5W） | `highPower` |
| 9（+W-） | `nonVolatileSettings.userPower` |

GD-77/GD-77S 的表（仅作说明，**不可直接抄到 UV380**）：

| 波段 | 档位 0..3 的分数（50/250/500/750mW） | 档位 5..7 的修正分数（2/3/4W） |
|---|---|---|
| VHF | 0.59, 0.73, 0.84, 0.93 | 0.60, 0.72, 0.77 |
| 220MHz | 0.62, 0.75, 0.85, 0.93 | 0.49, 0.64, 0.71 |
| UHF | 0.62, 0.75, 0.85, 0.93 | 0.49, 0.64, 0.71 |

`trx.c:936-953`。DM-1801/RD-5R 用各自的表，数值不同。用户指南承认低于 1W 的精度“最多约 80%”，50mW 可能低于 PA 最小工作点并产生杂散（`docs/OpenGD77_User_Guide.md:367-374`）。

### 3.4 AT1846S、HR-C6000 与 GPIO

- **AT1846S**
  - `trxActivateTx()` 先进入模拟/数字 TX 模式，然后写 `AT1846S reg 0x0A` 的 `[14:11]` 字段为 `padrv_ibit`，最后写 DAC（`trx.c:890-924`）。
  - `padrv_ibit` 来自校准表 `CalibrationSection_PADRV_IBIT`（`calibration.c:179-184`），每波段一个值；`trxUpdateAT1846SCalibration()` 也会写一次（`trx.c:1094-1095,1145-1146`）。
  - 注意：这个 iBit 是**按波段标定的固定 TX 驱动位**，不是按档位细分。真正的细分由 DAC0 完成。
  - 项目里有一个被注释掉的 `NEW_PA_CONTROL` 分支（`trx.c:28,760,843,1145`），当前未启用；不要把它当作实际路径。
- **HR-C6000**
  - `trxUpdateC6000Calibration()` 写的是 `DACDATA_SHIFT`、`Q_MOD2_OFFSET`、`PHASE_REDUCE`、`TWOPOINT_MOD`（`trx.c:1026-1055`），分别用于音频/调制/频偏/VCXO 两点调制，都不设定 PA 输出功率。
  - DMR 链路调制度由 C6000 Q 分量决定（`trxUpdateAT1846SCalibration()` 的 `CalibrationSection_XMITTER_DEV_*` 等也是调制参数），不是 PA 功率档位。
- **GPIO**
  - RX 时 PA 关、DAC 归零（`trx.c:762-770` 或 `NEW_PA_CONTROL` 分支的对应逻辑）。
  - TX 时按 `trxCurrentBand[TRX_TX_FREQ_BAND]` 打开 `VHF_TX_amp_power` 或 `UHF_TX_amp_power`（`trx.c:829-839,911-919`）。
  - 射频波段选择(`trxCurrentBand`) 同时影响校准选表、分数表和 PA GPIO。
- **5W+**
  - 没有额外的硬件限流/闭环；`MAX_PA_DAC_VALUE` 只是软件坐标准上限。`userPower` 用原始 DAC，所以可以绕过 5W 端点。UV380 上尤其不能照搬。

### 3.5 是否有实时功率检测/闭环？

**没有。** 证据如下：

- ADC 轮询只有通道 1（电池）、3（VOX）、26（MCU 温度），`firmware/source/interfaces/adc.c:96-114`；没有 PA 电流、前向/反向功率或电池温度通道。
- 电池电压用于：
  - 平均与显示（`firmware/source/interfaces/wdog.c:72-99`）；
  - 低电压告警/关机（`firmware/source/main.c:985-1045`），没有按电压降低功率的控制。
- 温度只用于电压/温度显示页，`TEMPERATURE_CRITICAL = 500`（50°C）只触发显示闪烁（`menuRadioInfos.c:26-27,305-365`），不关闭或降低 TX 功率。文档还明确说这是 MCU 温度，不是 PA 或电池温度（`docs/OpenGD77_User_Guide.md:1136-1143`）。
- `trxGetPA_DAC_Drive()` 返回的是**设定值**，不是测量值（`trx.c:993-996`）。
- Hotspot 的 MMDVM RFLevel 是对端请求的功率设定，不是测量回读。
- 因此 OpenGD77 的 PA 控制是开环的（硬件上可能有模拟 APC 电路，但 MCU 不读回、不做软件修正）。UV380/AetherDX 当前同样没有功率回读；不要凭空假定有。

### 3.6 其他限制

- `txFreqLimited` / `BAND_LIMITS_*` 是**发射频率**限制（`settings.h:34`、`settings.c:211-216`），不是功率限制。
- 除 `MAX_PA_DAC_VALUE`、档位表、用户输入范围外，没有按波段/时段/温度的功率上限。
- 用户手册明确说最大功率、校准精度、散热和天线驻波由用户负责（`docs/OpenGD77_User_Guide.md:367-374,1598-1602`）。

---

## 4. 与 AetherDX / OpenRTX 当前实现对比

### 4.1 当前数据结构与 UI

| 项目 | 当前 AetherDX/OpenRTX | 依据 |
|---|---|---|
| 信道功率类型 | `channel_t.power` 是 `uint32_t`，单位 mW | `openrtx/include/core/cps.h:225-260` 中的 `:234` |
| RTX 配置类型 | `rtxStatus_t.txPower` 是 `uint32_t`，单位 mW | `openrtx/include/rtx/rtx.h:33` |
| 传递路径 | `state.channel.power` → `rtx_cfg.txPower` | `openrtx/src/core/threads.c:88-93` |
| 默认值 | `cps_getDefaultChannel()` 设 1000mW | `openrtx/src/core/cps.c:34` |
| UI 宏菜单 | 只有 3 档：1000 ↔ 2500 ↔ 5000 mW | `openrtx/src/ui/default/ui.c:1188-1203` |
| 顶栏显示 | 把 mW 除以 1000，只保留一位小数（`2.5W`） | `openrtx/src/ui/default/ui_menu.c:1778-1793` |
| 语音提示 | 只按 W 格式播报 `power/1000 . (power%1000)/100` | `openrtx/src/core/voicePromptUtils.c:147-163` |
| UV380 原生 CPS | `power : 2`，读取后映射：3→5000、2→2500、其他→1000 | `platform/drivers/CPS/cps_data_MDUV3x0.h:92-94`、`platform/drivers/CPS/cps_io_native_MDUV3x0.c:51-62` |
| CPS 写回 | UV380 原生驱动只读，没有 `cps_writeChannel` 实现 | `platform/drivers/CPS/cps_io_native_MDUV3x0.c` 全文 |
| VFO 持久化 | `vfo_data` 保存整个 `channel_t`，包含 `power`；版本检查为 `CPS_VERSION_NUMBER` | `openrtx/src/core/vfo.c:13-16,34-49,58` |
| 记忆信道持久化 | 没有写入 codeplug 的路径；UI 修改只改运行态 `state.channel` | 同上；`openrtx/src/ui/default/ui.c:1188-1203` |
| 温度/热保护 | UV380 平台无温度 ADC 使用；没有功率降额 | `platform/targets/MD-UV3x0/platform.c:75-99`、`platform/targets/MD-UV3x0/hwconfig.c:77` |
| 电池 | 有 `platform_getVbat()` 和电量计算；UI 只在低电量且未发射时切低电屏，发射时不触发；没有功率降额 | `platform/targets/MD-UV3x0/platform.c:75-83`、`openrtx/src/ui/default/ui.c:1598-1620`、`openrtx/src/core/battery.c` |

### 4.2 当前 AetherDX 功率通路（ASCII 参考）

```text
UV380 原生 CPS 2-bit power ──┐
UI 宏菜单(3档) ───────────────┼──> channel.power (uint32 mW)
VFO 记录 ─────────────────────┘           │
                                           v
                              rtx_cfg.txPower (uint32 mW)
                                           │
                                           v
                      radio_enableTx()  (platform/drivers/baseband/radio_UV3x0.cpp:185-203)
                                           │
                     power = clamp(txPower/1000, 1W, 5W)
                                           │
                     txpwr_lo / txpwr_hi (8-bit APC 端点)
                     ├─ VHF: 5 个频率校准点，线性插值
                     └─ UHF: 9 个频率校准点，线性插值
                                           │
                     apc = lo + (hi-lo)/4 * (power_W - 1)
                                           │
                     DAC->DHR12L1 = (uint8_t)apc * 0xFF
                                           │
                     RF_APC_SW / PA_SEL_SW / TX_PA_EN 控制射频通路
```

驱动实现要点：

- `txpwr_lo` / `txpwr_hi` 是 `uint8_t`，注释为 “APC voltage for TX output power control”（`radio_UV3x0.cpp:25-26`）。
- 当前 `radio_enableTx()` 把 1..5W 钳位，然后做浮点线性插值（`radio_UV3x0.cpp:197-203`）。
- `radio_updateConfiguration()` 从 `mduv3x0Calib_t` 取端点，通过 `interpCalParameter()` 做**频率上的线性插值**（`radio_UV3x0.cpp:307-330`）；VHF 5 点、UHF 9 点。`interpCalParameter()` 本身在 `openrtx/src/core/utils.c:13-42`。
- APC 值是 8 位，STM32 DAC 写 `DHR12L1` 时使用 `apc * 0xFF` 的现有写法（`radio_UV3x0.cpp:203`）；不要把 OpenGD77 的 12 位 `0..4095` 数字直接搬过来。
- `radio_enableTx()` 最后先开 `TX_PA_EN` 和 `RF_APC_SW`（`radio_UV3x0.cpp:239-252`），实际 DAC 值在此前已经写好；目前没有“读完 PA 状态再修正”的步骤。
- `radio_enableRx()` / `radio_disableRtx()` 会清 `TX_PA_EN`、`RF_APC_SW` 并把 DAC 置 0（`radio_UV3x0.cpp:145-152,271-279`）。发射安全门仍由 `config->txDisable` 在 `radio_enableTx()` 开头挡住（`:187`），AetherDX 已有的 `pttDisable` 不应被功率功能绕过。

### 4.3 AetherDX 工厂校准布局（ASCII 参考）

`openrtx/src/core/calibInfo_MDx.h` 的结构（实际头文件路径 `openrtx/include/calibration/calibInfo_MDx.h:23-35`）：

```text
struct CalData {
    uint8_t freqAdjustMid;        // VCXO 调谐中点
    freq_t  rxFreq[9];
    freq_t  txFreq[9];
    uint8_t txHighPower[9];       // 高功率端点，每频点 1 字节
    uint8_t txLowPower[9];        // 低功率端点，每频点 1 字节
    uint8_t rxSensitivity[9];
    uint8_t sendIrange[9];
    uint8_t sendQrange[9];
    uint8_t analogSendIrange[9];
    uint8_t analogSendQrange[9];
};

mduv3x0Calib_t {
    struct CalData uhfCal;        // UHF：9 个频点
    struct CalData vhfCal;        // VHF：5 个频点
}
```

NVM 读取位置（`platform/drivers/NVM/nvmem_MDx.c:132-143,160-173`）：

```text
Security register 1（0x1000 基址）
  UHF: 0x10 txHighPower[9], 0x20 txLowPower[9]
  VHF: 0x19 txHighPower[5], 0x29 txLowPower[5]
Security register 2（0x2000 基址）
  UHF: 0x30 sendIrange, 0x40 sendQrange,
       0x70 analogSendIrange, 0x80 analogSendQrange,
       0xb0 频率 BCD（9 组）
  VHF: 0x39/0x49/0x79/0x89，频率 BCD 在 0x00（5 组）
```

结论：AetherDX 已经拥有**每台机器、每个频点**的 1W/5W 两个端点；它没有中间档位或低于 1W 的独立校准点。这比 OpenGD77 的 5MHz 粗槽更细（频率上），但功率方向只有两个端点。

### 4.4 AetherDX 当前限制（对应本任务关心的“整数 mW？枚举？3 档宏菜单？”）

1. **类型上不是枚举**：`channel.power` 和 `txPower` 都是 `uint32_t` 毫瓦，不是枚举。`channel_t` 里没有 step/enum 字段。因此底层数据模型本来就支持任意整数 mW，但上层只喂 3 个值。
2. **UI 是 3 档宏菜单**：`1000 → 2500 → 5000 → 1000`（`ui.c:1188-1203`），没有 mW 细档、没有长按语义、没有 `+W-` 原始 DAC 入口。
3. **CPS 是 2-bit 三值**：`0/1/2/3` 被读成 1W/2.5W/5W（`cps_io_native_MDUV3x0.c:51-62`）；不能存 10 档或 0.5W 步进。
4. **驱动范围是 1..5W**：显式 `max(min(power,5.0),1.0)`（`radio_UV3x0.cpp:197-199`）；低于 1W 被抬到 1W，高于 5W 被压到 5W。
5. **驱动插值是线性的**：`lo + (hi-lo)/4*(W-1)`，没有 OpenGD77 的分数修正，也没有逐档校准表。
6. **频率插值已比 OpenGD77 细**：VHF 5 点 / UHF 9 点、线性插值；不应为了移植而倒退回 5MHz 最近槽。
7. **没有低于 1W 的校准/验证**，也没有高于 5W 的端点；没有 5W+。
8. **没有每信道细档持久化**：VFO 会随 `channel_t` 保存；记忆信道从 CPS 读 2-bit 值，UI 细档修改是运行态，切信道即失。UV380 原生 CPS 也不支持写回。
9. **没有热/电池降额**：无 PA 温度、无 PA 电流、无 TX 时长限制；低电屏在发射中还会被跳过，避免 PA 吸血导致误触发。
10. **显示/语音格式只考虑 W**：`ui_menu.c` 只一位小数，`vp_announcePower()` 只播报 W，按 100mW 截断。加入 <1W 档位前必须改格式，否则 250mW 会显示成 0.2W、语音也会错。
11. **没有 UV380 的功率校准 UI**：当前直接使用只读工厂校准区，不能逐台微调。

### 4.5 与 OpenGD77 的差异总结

| 维度 | OpenGD77 | AetherDX UV380 |
|---|---|---|
| MCU / RF | MK22 + AT1846S + HR-C6000 | STM32F4 + AT1846S + HR-C6000 |
| 支持机型 | GD-77/77S、DM-1801、RD-5R | TYT MD-UV380/390 |
| 功率档位 | 10 个 UI 档位 + 原始 DAC 覆盖 | 3 个来源值，但 mW 数据类型允许细分 |
| 功率校准 | 每 5MHz 两个端点（1W/5W），另加平台分数表 | 每频点两个端点（VHF 5 点 / UHF 9 点），频率线性插值 |
| 校准来源 | GD-77 等机器的 0xF000 Flash 表 | UV380 安全寄存器 1/2 的工厂校准 |
| DAC 宽度 | 12 位（0..4095） | 8 位 APC 校准值 → STM32 DAC 左对齐 |
| 功率列表显示 | mW/W，+W- | 只显示 W（1 位小数） |
| 实时测量 | 无 | 无 |
| 低电/温度保护 | 低电告警/关机；MCU 温度显示 | 低电 UI 屏/电量；无 PA 温度 |
| 许可证 | GPL v2 + 附加限制 + 原厂二进制 | GPL-3.0-or-later |

---

## 5. 可落地的移植方案

### 5.1 建议档位表

**首版（推荐、可直接实现）：**

| 索引 | 目标功率 | 说明 |
|---:|---:|---|
| 0 | 1000mW | 与工厂低功率校准点一致 |
| 1 | 1500mW | 插值 |
| 2 | 2000mW | 插值 |
| 3 | 2500mW | 保留原 UV380 CPS 中功率点 |
| 4 | 3000mW | 插值 |
| 5 | 3500mW | 插值 |
| 6 | 4000mW | 插值 |
| 7 | 4500mW | 插值 |
| 8 | 5000mW | 与工厂高功率校准点一致，硬上限 |

- 0.5W 步进足以体现“细分”，且所有值都在 1W/5W 校准端点之间，不需要猜测 PA 的低功率阈值。
- 保留 2.5W，兼容现有 UV380 CPS 的 “Mid” 值和 AetherDX 现有行为。
- 不加入 1W 以下的档位；不加入 5W 以上；不移植 `+W-`/User Power 原始 DAC。

**第二阶段（必须先在 UV380 上测量/验证，默认关闭或实验选项）：**

| 可选目标 | 前提 |
|---:|---|
| 250mW | 逐台/至少逐批次测量 DAC→实际功率和杂散，确认 PA 不进入异常区 |
| 500mW | 同上 |
| 750mW | 同上；作为 1W 前的过渡档 |
| 50mW / 100mW | **不建议首版加入**。可能低于 PA 有效工作点，需频谱验证；OpenGD77 自己也警告 50mW 可能产生杂散 |

- 如果用户坚持 20mW：OpenGD77 没有该档位，UV380 也没有校准依据；在未实测前应明确拒绝，不能仅靠线性缩放 DAC 实现。
- 如果坚持 1.5W 等更细：可以使用 0.25W 步进，但顶栏显示/语音必须能表达两位小数，且插值精度更依赖 PA 线性度。默认不建议超过 0.5W 分辨率。

### 5.2 数据结构与持久化

**首版建议：不新增持久化字段。**

- 继续用 `channel.power` / `rtxStatus.txPower` 的 `uint32_t` 毫瓦作为**唯一真值**。
- 在公共代码（不放硬件驱动里）加一个编译期档位表和辅助函数，例如：

  ```c
  /* 说明性伪代码，不是仓库已有 API */
  static const uint32_t tx_power_steps_mw[] = {
      1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000
  };
  uint32_t power_step_next(uint32_t current, bool dir);
  uint32_t power_step_nearest(uint32_t requested);
  bool power_is_valid_step(uint32_t power);
  ```

  - 档位索引只在 RAM/局部变量里使用；**不要把枚举/索引再存进 `channel_t`**，否则 mW 和索引两个真值会不同步。
  - 需要 enum 时，只定义在公共头文件内做代码可读性，不能作为 NVM 字段。
- **持久化**：
  - VFO：`vfo.c` 已保存整个 `channel_t`，细档 mW 会自动随 VFO 保存，无需改结构或版本。
  - 记忆信道：原生 UV380 CPS 的 2-bit 字段无法表示细档，AetherDX 当前也没有 codeplug 写回。因此首版对记忆信道的细档修改是**运行时覆盖**，切信道后回到 CPS 值。
  - 如果产品要求“每信道永久记忆细档”，建议后续做 **AetherDX 自有 NVM 的 sidecar 覆盖表**（按信道索引/版本/校验和），不要改 UV380 CPS 字段，也不要往 `channel_t` 里加字段。改 `channel_t` 会影响所有平台，并改变 `vfo_data` 的持久化布局；`CPS_VERSION_NUMBER` 检查（`vfo.c:41`）和旧 VFO 数据迁移都要处理，代价远大于首版收益。
  - 如果以后确实要加全局设置（例如“默认细档功率”），必须追加到 `struct settings` 末尾，绝不能插入中间；这是仓库的持久化规则。
- 结论：**保持 `channel.power` 兼容，不新增 enum 字段；档位表只是编译期常量。**

### 5.3 映射算法（首版）

现有 AetherDX 的频率插值应保留：

1. `radio_updateConfiguration()` 先按波段选 VHF/UHF 校准，用 `interpCalParameter()` 在频率上得到 `txpwr_lo`、`txpwr_hi`。
2. 对目标 `P_mW`（已限制在 1000..5000）：
   ```

   apc = lo + (hi - lo) * (P_mW - 1000) / 4000
   ```

   为避免浮点、减少平台差异，建议用整数运算并做四舍五入；结果必须钳在 0..255。当前代码等价于这个公式的浮点写法。
3. 写 DAC 时沿用现有 8 位 APC 缩放（`apc * 0xFF`）；**不要**把 OpenGD77 的 `0..4095` 直接代入。若以后把 `* 0xFF` 改成标准左对齐 `<<4`，会改变实际电压，必须重新测功率，不能当作等价重构。
4. `P_mW` 或频率改变时重算，保持现有 `rtx_configure` → `radio_updateConfiguration()` → `radio_enableTx()` 路径。
5. 首版不建议加 OpenGD77 的分数修正。若实测发现 2/3/4W 偏差大，再引入**UV380 自己的**修正表，例如对每个波段、每个档位存一个 fractional 值或直接存测得的 APC 码。分数表应放在 AetherDX 自己的校准数据里，并带版本/默认值（缺省 1.0 退化为线性）；不要从 GD77 抄数。
6. 如果以后要支持 <1W：应采用 OpenGD77 的“低端 = `lowPower * 实测比例`”思路，而不是把 0..1W 直接线性插值到 0；但比例必须来自 UV380 实测，不能沿用 GD77 的 `0.59/0.73/0.84/0.93` 等值。
7. 5W 是上限：`txpwr_hi` 已对应工厂高功率点，任何情况下都不得从 `highPower` 继续外推；`+W-` 不移植。

### 5.4 校准：哪些要重新测

**可直接保留的：**

- 每台 UV380 工厂校准中的 `txLowPower[]` / `txHighPower[]` 及其频点（`nvmem_MDx.c:132-143,160-173`）。
- 每频点的线性插值 `interpCalParameter()`（`utils.c:13-42`），这比 OpenGD77 的 5MHz 最近槽更细。
- VHF/UHF 分别处理；VHF 5 点、UHF 9 点不要混用。

**必须按 UV380 重新测/验证的：**

- 1W–5W 中间档的实际功率 vs APC 曲线。工厂表只有两端；线性映射是近似，AetherDX 现在也没有中间档验证数据。
- 如果要 <1W：低端每个档位的 DAC 比例/绝对码，PA 阈值、杂散和效率。
- 如果要高于 5W：没有工厂校准点，绝对不要通过外推实现。
- `fractionalPowers` 的数值本身：**不能沿用 GD77**（结论见下文 5.8）。
- AT1846S 是否需要在 UV380 上改变 TX output/PA 驱动位来配合；当前 AetherDX 只使用 AT1846S 的默认/带宽配置，OpenGD77 的 `padrv_ibit` 是 GD-77 校准项，不能直接移植。
- 温度/电压对输出的影响：UV380 无 PA 温度采样；至少要在不同电池电压和温度下验证高功率端点，不能假定恒定。
- 功率计/频谱仪验证：50Ω 假负载、各波段至少覆盖工厂校准频点（VHF/UHF）和上下边频，检查谐波/杂散，确认 5W 上限和热设计。

**测量建议：** 先测每台机器的 1W/5W 端点是否与工厂值一致；再以 0.5W 为目标记录 APC 码—功率曲线，决定是否采用线性或修正表。若无法做逐台测量，至少要用若干台 UV380 验证曲线形状，并明确标定“插值/未校准”。不要把“菜单显示 2.5W”当成“实测 2.5W”。

### 5.5 UI / 菜单交互

- 复用现有宏菜单 item 6（`ui.c:1186-1204`）：把它从 3 值切换改为档位表上下循环。
- 顶栏显示：
  - `>=1000mW`：保留 `W` 格式；0.5W 步进下一位小数足够（`1.5W`、`2.5W`）。
  - `<1000mW`：显示 `mW`（如 `500mW`），不能继续用 `x.yW` 截断。
  - 需要修改 `ui_menu.c:1778-1793` 和 `vp_announcePower()`（`voicePromptUtils.c:147-163`）；`PROMPT_MILLIWATTS` 已存在（`openrtx/include/core/voicePrompts.h:99`）。
- 语音：>=1W 用 W，<1W 用 mW；不要对 250mW 说成 0.2W。
- 如果实现“每信道临时细档”但没有持久化，建议在 UI 或文档中明确：记忆信道的功率覆盖不写 CPS；VFO 会保存。避免用户以为像 OpenGD77 一样永久保存。
- 可选：长按用于快速跳到最高/最低档，但不要引入 5W+。首版无需长按。
- 不需要为功率新增 `settings_t` 字段；如需把“当前 Master 默认功率”做成跨重启的全局值，再考虑追加字段并处理设置迁移。

### 5.6 安全上限与热/电池保护

**硬限制（必须实现）：**

- 首版下限 1000mW，上限 5000mW；任何来源（CPS、UI、语音、文件）都先校验，再在驱动入口再钳一次。
- 不得实现 `userPower` 原始 DAC 写入，不得实现 5W+ 档位。
- 保持 `txDisable`/`pttDisable` 的发射门；功率选择不能绕过只收信道或 UI 锁定。
- 驱动中 `apc` 限定 0..255；`txpwr_lo`/`txpwr_hi` 取到的值作合理范围检查，异常时使用安全低值而不是任意外推。
- 不要改变现有 DAC 写法的实际电压刻度，除非同步重测全部功率点。

**热/电池保护（AetherDX 需要新增，OpenGD77 不能提供现成算法）：**

- UV380 没有可用的 PA 温度 ADC；无法做真实 PA 温度闭环。能做的是开环策略：
  - 发射超时（TOT）或高功率最长连续发射时间：超时自动结束发射，避免用户忘记松开；
  - 高功率占空比限制（例如发 N 秒/停 M 秒）或用户可选“长时间发射自动降到中功率”；
  - 低电池电压时禁止或降低高功率（利用 `state.v_bat` / `platform_getVbat()`）。具体阈值和迟滞必须在真实 UV380 上测，不要在未测情况下硬编码成“看起来合理”的数字。
- 低电策略应放在 rtx/UI 策略层，不要放进 RF 驱动；驱动只执行传入的 `txPower` 并执行硬上限。AetherDX 当前低电检查在 `ui.c:1598-1620`，且发射中会跳过，新增的降额/禁止逻辑需要明确与它配合。
- 不要因“过热保护”去读一个不存在的温度通道；也不要把 MCU 温度当作 PA 温度。
- 高功率 5W 的连续发射时间和散热取决于天线驻波、环境温度和电源；文档/实现中应提示用户负责。OpenGD77 文档也是这个立场（`docs/OpenGD77_User_Guide.md:1598-1602`）。

### 5.7 建议实现步骤

1. **公共层**：新增或放一个功率档位表 + nearest/next/prev/valid 辅助函数；保持 mW 为唯一单位。
2. **UI 层**：宏菜单 item 6 改为遍历 9 档；改顶栏格式；改语音提示。
3. **驱动层**：确认 `radio_enableTx()` 对任意 1000..5000mW 的线性映射；驱动入口再次限制范围；不修改校准结构和 DAC 写法。
4. **持久化**：确认 VFO 自动保存；记忆信道行为写进注释/用户说明。首版不做 sidecar。
5. **测试**：
   - 主机单元测试：档位表边界、nearest、2.5W 保留、1000/5000 精确命中端点、异常输入钳位；
   - 如果条件允许，主机测试 `radio` 映射公式（不依赖硬件）；
   - 真机：功率计/假负载测每档、各波段、不同电压；频谱检查；热测试。
6. **第二阶段（可选）**：UV380 实测修正表 / <1W 实验档 / 每信道持久化 sidecar。
7. **文档**：写清“UI 档位 ≠ 实测精度”“记忆信道细档不持久化”“5W 上限”“不支持 +W-”。

### 5.8 给实现者的三个明确回答

**（1）UV380 上建议移植哪些档位？**

首版只移植 **1.0–5.0W、0.5W 步进的 9 档**，使用现有 `channel.power` 的 mW 值：`1000,1500,2000,2500,3000,3500,4000,4500,5000`。这完全在 AetherDX 现有校准端点和 UV380 官方 CPS 的物理范围内。0.25/0.5/0.75W 属于“需实测后开放”的实验档；50mW、100mW、20mW 不进入首版；5W+ 永远不移植。

**（2）低于 1W 的 `fractionalPowers` 是否可以沿用 GD77 表？**

**不可以。** 原因：

- `fractionalPowers` 是每个平台一张表：GD-77/GD-77S 与 DM-1801、RD-5R 各不相同（`trx.c:936-955`），其中一些值原样注释“未校准”；
- 它是针对 GD-77 等机型的 PA、AT1846S 驱动位、DAC 12 位刻度和工厂校准端点拟合的，不是通用 PA 物理常数；
- UV380 的 PA 链、STM32 8 位 APC、工厂校准频点和 DAC 刻度都不同；
- OpenGD77 自己承认 <1W 精度约 80%，50mW 可能低于 PA 工作点并有杂散（`docs/OpenGD77_User_Guide.md:370-374`）。把这些数字搬过去只会继承不可验证的误差。
- 可以借鉴“端点 + 分数/修正表 + 安全钳位”的**结构**，但数值必须在 UV380 上重新测量；首版不使用分数表，直接用现有线性端点映射。

**（3）AetherDX 最小实现路径？**

- 不改 `channel_t`、不改 `settings_t`、不改 CPS、不改校准区、不改 `calibInfo_MDx.h`；
- 加档位表和 UI 循环 + mW 显示/语音；
- 驱动沿用现有 `1..5W` 线性 APC 映射（必要时把浮点改成整数，但不改语义）；
- VFO 天然持久化，记忆信道临时覆盖；
- 5W 硬上限，不做 +W-，不做 <1W；
- 之后用 UV380 实测决定是否加修正表/低功率档位/每信道 sidecar。

### 5.9 风险清单

| 风险 | 说明 | 缓解 |
|---|---|---|
| 实际功率不准 | 中间档由 1W/5W 端点线性插值，PA 不一定线性 | 实测/标定；首版文档明确；后续修正表 |
| 低功率杂散 | <1W 时 PA 可能未进入最佳区 | 首版不提供；实测后再开放 |
| 超功率损伤 | +W- 或 >5W 外推可能超过 PA 设计 | 不移植 +W-；硬上限 5W；驱动入口钳位 |
| 记忆信道“设置丢失” | 原生 CPS 2-bit，不能存细档 | 说明只生效到切换信道；需要时做 AetherDX sidecar |
| VFO 存储 ABI | 改 `channel_t` 会改 `vfo_data` 大小/布局 | 首版不加字段；如必须加，更新版本/迁移 |
| 显示/语音错误 | 现有格式只有 W 和一位小数 | 先改 mW 格式和提示再开放 <1W |
| 热/电压问题 | UV380 无 PA 温度/电流回读 | 开环 TOT/占空比/低压策略，实测阈值；提示用户 |
| 许可证 | OpenGD77 有额外限制和原厂二进制 | 不复制代码/表格；独立实现；见第 6 节 |
| 共享平台影响 | `channel.power` 被其他平台共用 | 档位表可做成通用默认，但 <1W/5W+ 仅 UV380 实现；不要硬编码平台假设 |
| 浮点确定性 | 当前用 float 插值 | 可用整数运算，但保持输出语义；测试端点/中点 |

### 5.10 可直接移植 vs 必须重做

| 类别 | 内容 |
|---|---|
| **可直接借鉴的逻辑/思路** | 0 = 跟随 Master、每个信道可覆盖；档位顺序和 1W/5W 端点概念；“端点 + 中间修正”的算法框架；UI 顶栏 + 语音提示；Hotspot RFLevel 近似映射；对 5W 以上/原始 DAC 保持警惕；安全钳位和验证习惯。 |
| **不可直接复制** | GD-77 `fractionalPowers` 数值；12 位 DAC 码；AT1846S `padrv_ibit` 校准值；5MHz 粗槽校准布局；`userPower` 原始驱动值；`+W-`/5W++ 档位；`POWER_LEVELS` 等 Code，除非自己重写（许可证原因也应重写）。 |
| **必须按 UV380 重测** | 每个目标功率的 APC 码；低于 1W 的低端比例；VHF/UHF 差异；不同频率的修正；电池电压、温度、驻波对输出的影响；PA 热/杂散边界。 |

---

## 6. 许可证注意

- OpenGD77 仓库的 `LICENCE` 是 GPL v2 文本；多数源文件头写 “GNU General Public License ... version 2 ... or any later version”。
- 但项目级 README 又明确写了使用范围限制：
  - “licensed under the GPL v2 and is intended for Amateur Radio and educational use only” (`README.md:52-53`)；
  - `firmware/readme.md:1-3` 更进一步写 “Use of this software for commercial purposes is strictly forbidden.”；
  - `README.md:9` 说明生成固件包含 Radioddity 原厂二进制（CODEC），因此“从知识产权角度分发最终二进制也有问题”。
- AetherDX / OpenRTX 本项目使用 GPL-3.0-or-later。即使把 GPL-2.0-or-later 解释为可以升级到 GPLv3，OpenGD77 的“仅业余/教育、禁止商业”附加限制及原厂二进制也使其不能作为可直接复制进 AetherDX 的代码来源。GPLv2-only 与 GPLv3 的兼容性本身也有问题。
- **因此本文只提炼行为和算法思路，不复制其源码。** AetherDX 实现时应：
  - 独立重新实现数据结构、函数和 UI；
  - 不复制 `fractionalPowers` 等经验表，改为自己的测量值；
  - 不复制原厂二进制、校准表内容或寄存器序列；
  - 不要复制注释/命名/宏定义到 AetherDX；
  - 参考其想法和公开文档时，记录来源和日期。若要把任何代码片段引入，先做许可证审查；在当前情况下建议不引入。
- 本文中的数值和公式是为了分析、对照而引用，不构成对 AetherDX 代码的直接复用许可。

---

## 附录 A：关键文件索引

### A.1 OpenGD77

| 文件 | 关键内容 | 行号 |
|---|---|---|
| `firmware/include/functions/settings.h` | `userPower`、`txPowerLevel`、`settingsStruct_t` | 58-106（功率字段 70、72） |
| `firmware/source/functions/settings.c` | 默认 Master/User Power、EEPROM 保存 | 29-30,57-78,217-224 |
| `firmware/include/functions/trx.h` | `trxSetPowerFromLevel`、`trxUpdate_PA_DAC_Drive`、`trxGetPowerLevel` | 83,103-106 |
| `firmware/source/functions/trx.c` | 功率选择、DAC 映射、PA/AT1846S/HR-C6000 控制 | 192-193,251,595-602,725-735,760-841,890-924,928-1010,1026-1055 |
| `firmware/include/functions/calibration.h` | `calibrationPowerValues_t`、`lowPower`/`highPower`、API | 68-72,90,95 |
| `firmware/source/functions/calibration.c` | 校准表布局、`calibrationGetPowerForFrequency` | 24-48,102-105,305-328 |
| `firmware/include/functions/codeplug.h` | codeplug 信道/区域结构、`libreDMR_Power` | 102-145 |
| `firmware/source/functions/codeplug.c` | 信道读取/保存、每信道最小功率常量 | 71,451-475,499-514 |
| `firmware/include/user_interface/uiGlobals.h` | `MAX_POWER_SETTING_NUM` | 83 |
| `firmware/source/user_interface/uiGlobals.c` | 档位文案表 | 28-29 |
| `firmware/source/user_interface/uiUtilities.c` | 增减档、显示、语音 | 1324-1325,1454-1456,1683-1820 |
| `firmware/source/user_interface/uiChannelMode.c` | 信道模式快捷键、GD-77S Power 模式 | 1007-1026,2706-2708 |
| `firmware/source/user_interface/uiVFOMode.c` | VFO 强制 Master、VFO 快捷键 | 85-86,1099-1118,2316-2319 |
| `firmware/source/user_interface/menuChannelDetails.c` | Ch Power 显示/编辑/保存、VFO N/A | 363-380,445-468,829-835,987-993,1205-1222 |
| `firmware/source/user_interface/menuOptions.c` | User Power 选项 | 30-39,207-210,469-479,587-597 |
| `firmware/source/hotspot/uiHotspot.c` | MMDVM RFLevel→档位 | 423-434,1766-1782 |
| `firmware/source/interfaces/adc.c` | ADC 通道、电池、MCU 温度 | 96-125,132-143 |
| `firmware/source/interfaces/wdog.c` | 电池平均 | 72-99 |
| `firmware/source/main.c` | 低电告警/关机 | 985-1045 |
| `firmware/source/user_interface/menuRadioInfos.c` | 温度显示与临界闪烁 | 26-27,305-365 |
| `docs/OpenGD77_User_Guide.md` | 功能、限制、Hotspot 映射 | 343-374,1126-1143,1452-1458,1595-1621 |
| `README.md`、`firmware/readme.md` | 许可证/附加限制/原厂二进制说明 | README 1-9,52-64；firmware/readme 1-3 |

### A.2 AetherDX / OpenRTX

| 文件 | 关键内容 | 行号 |
|---|---|---|
| `openrtx/include/core/cps.h` | `channel_t`、`uint32_t power`（mW） | 225-260（234） |
| `openrtx/include/rtx/rtx.h` | `txPower`（mW） | 33 |
| `openrtx/src/core/threads.c` | 把 `state.channel.power` 送入 `rtx_cfg.txPower` | 88-93 |
| `openrtx/src/core/cps.c` | 默认信道 1W | 34 |
| `openrtx/src/ui/default/ui.c` | 3 档宏菜单、低电检查 | 1186-1204,1598-1620 |
| `openrtx/src/ui/default/ui_menu.c` | 顶栏功率显示（W） | 1778-1793 |
| `openrtx/src/core/voicePromptUtils.c` | 语音功率（W） | 147-163 |
| `openrtx/include/core/voicePrompts.h` | 已有 mW/W 提示词 | 99-101 |
| `platform/drivers/baseband/radio_UV3x0.cpp` | APC 端点、1..5W 线性映射、DAC/PA 时序 | 25-26,185-203,239-252,291-330,365-368 |
| `openrtx/src/core/utils.c` | 频率校准线性插值 `interpCalParameter` | 13-42 |
| `openrtx/include/calibration/calibInfo_MDx.h` | `CalData`、`txHighPower`/`txLowPower`、UV380 dual-band | 23-35,45-50 |
| `platform/drivers/NVM/nvmem_MDx.c` | 安全寄存器读取 VHF/UHF 校准 | 125-178 |
| `platform/drivers/CPS/cps_data_MDUV3x0.h` | UV380 CPS `power : 2` | 92-94 |
| `platform/drivers/CPS/cps_io_native_MDUV3x0.c` | 2-bit→1W/2.5W/5W；只读 | 34-62 |
| `openrtx/src/core/vfo.c` | VFO 持久化 `channel_t`、版本检查 | 13-16,34-49,58 |
| `platform/targets/MD-UV3x0/platform.c` | ADC：VBAT/MIC/VOL；无 PA 温度/电流 | 75-99 |
| `platform/targets/MD-UV3x0/hwconfig.h` | 电池类型、ADC 通道 | 24-32,61-62 |
| `platform/drivers/baseband/HR_C6000_UV3x0.cpp` | C6000 初始化/调制，无功率控制 | 39-98,126-171,174-209 |
| `platform/drivers/baseband/AT1846S_UV3x0.cpp` | AT1846S 初始化/带宽/模式；不按档位调功率 | 12-80,82-145 |
| `docs/aetherdx/OpenGD77-代码解析.md` | 既有 OpenGD77 总体分析（背景） | 全文 |

---

## 附录 B：核对记录

- 本文所有 OpenGD77 结论来自对 `firmware/`、`docs/`、`README.md` 的静态检索/阅读，未使用预编译固件或原厂二进制。
- 搜索关键词包括：`txPowerLevel`、`userPower`、`libreDMR_Power`、`POWER_LEVELS`、`MAX_POWER_SETTING_NUM`、`PowerSettings`、`lowPower`、`highPower`、`calibrationGetPowerForFrequency`、`fractionalPowers`、`PADRV_IBIT`、`DAC_SetBufferValue`、`TEMP`、`ADC`、`TX_amp_power`、`rf_power`。
- OpenGD77 的 CPS 桌面端源码不在当前参考仓库内；CPS 字段语义是从固件读取路径、结构体字段、用户指南和 UI 反推的，没有把外部 CPS 源码当作已验证依据。
- 目标工作区分析快照为提交 `29cfc894`；写着“当前”的 AetherDX 行号会随后续提交变化，实施前应以最新代码复核。
- 未运行编译、单元测试或真机测量；第 5 节的校准/功率数据均为实施建议，不是实测结果。
