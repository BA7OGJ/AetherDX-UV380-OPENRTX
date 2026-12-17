<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS KISS TNC 与无 DMR 的 MD-UV380 构建

适用对象：AetherDX 的 TYT MD-UV380/390（`PLATFORM_MDUV3x0`）。
本文记录把 USB VCOM 做成可选 KISS TNC、用 Meson 选项构建不含 DMR 的 APRS
固件，以及在 MD-UV380 上把 FM 接收音频接入 APRS 解调的方法。所有改动仅本地
提交，未推送。

## 1. 构建：去掉 DMR 的 APRS 固件

默认构建仍包含 DMR。新增 Meson 选项 `dmr_uv380`：

```bash
meson setup build_cm4_aprs --cross-file cross_cm4.txt -Ddmr_uv380=false
meson compile -C build_cm4_aprs openrtx_mduv3x0_bin openrtx_mduv3x0_wrap
```

- `-Ddmr_uv380=false` 时，Meson 不再把 `HR_C6000_DMR_UV3x0.cpp`、
  `DMRVoice_UV3x0.cpp`、`AMBE_UV3x0.cpp`、`AMBE_UV3x0_asm.S`、`OpMode_DMR.cpp`、
  `DMRLC.c` 和 `dmrUtils.c` 链接进 UV380 镜像。
- `hwconfig.h` 不定义 `CONFIG_DMR`，因此界面没有 DMR 模式，USB 调试控制台也没
  有 `DMR?`/`DMRRST`；APRS 接收、APRS 菜单、信标发射和 KISS 仍保留。
- AMBE donor 固定占位段仍保留在镜像中（`AMBE_UV3x0_bin.S` 填 `0xFF`），所以
  flash 布局和 UV380 刷机 wrap 仍兼容。无 DMR 构建**不包含**任何 donor 代码，
  也不需要合并 donor。
- 当前本地构建实测（2026-12-16，I2S 接收版，WSL）：
  - 无 DMR：`flash` 243,720 / 430,972 B（56.55%），`codec` 297,904 B（占位），
    `flash_tail` 0 / 139,476 B，`smallram` 20,024 B，`bin` 728,876 B，
    `wrap` 729,388 B。
  - DMR 开启并带 KISS：`flash` 265,280 / 430,972 B（61.55%），`smallram`
    23,672 B。
- 默认 `dmr_uv380=true`，原有 DMR 镜像不受影响。选项只影响 MD-UV380 目标。

## 2. KISS 串口开关

`platform/targets/MD-UV3x0/hwconfig.h` 定义了 `CONFIG_APRS_KISS`。设置保存在
`settings_t` 末尾的 `aprsKissEnabled` 字段（旧 EEPROM 数据按现有长度迁移逻辑自动
补默认值 0）：

- APRS 菜单 → Settings → `KISS Port`：`Off`（默认）/ `On`。
- `Off`：USB VCOM 保持原来的 APRS 文本调试控制台，支持 `APRS?`、`APRSRST`
  （以及带 DMR 的构建中的 `DMR?`、`DMRRST`）。
- `On`：USB 调试线程停止解析文本命令，VCOM 变成标准 KISS TNC 端口。此时文本
  调试命令不可用，需回到电台菜单把 `KISS Port` 关掉；设置由现有的设置防抖逻辑
  写入 EEPROM。
- `aprsKissEnabled` 位于 `settings_t` 底部，且由 `CONFIG_APRS_KISS` 保护，不影响
  其他平台的结构体布局。`state_init()` 会把它归一化为 0/1。

## 3. FM 接收音频：I2S PCM 而非 MCU ADC

MD-UV380/DM-1701 同板系的 STM32 ADC 只接音量电位器、电池和咪头电平检测，**FM
接收音频没有接到 MCU 的 ADC 引脚**。因此原先假设的
`SOURCE_RTX → SINK_MCU` ADC2/PC3 采样路径收不到射频音频：DMA 可以正常搬运，
但数据始终是近似直流的噪声底。

实际可用的接收音频路径在 HR_C6000 的 I2S 接口：

- AT1846S 鉴频 → C6000 FM 接收链 → C6000 I2S3 PCM（8 kHz、16 bit，左右声道
  内容相同）→ STM32 I2S3 从机接收。
- `fmMode()` 写 `0xE0 = 0x89`（关闭 LineIn1 麦克风输入、LineOut2、I2S 从机
  模式）和 `0xE2 = 0x06`（codec/DAC 输出与 anti-pop 使能，参照 OpenGD77 的
  `HRC6000SetFMRx()` / `MultiInit4`）。
- FM 音频馈通由 `0x36` 控制，接收使能由 `0x26` 控制：
  - `radio_enableAfOutput()`：`0x36 = 0x02`、`0x26 = 0xFD`。
  - `radio_disableAfOutput()`：`0x36 = 0x00`、`0x26 = 0xFE`。
  - `audio_MDx.cpp` 对 `SOURCE_RTX → SINK_SPK` 与 `SOURCE_RTX → SINK_MCU` 两条
    路径做引用计数，静噪关闭扬声器路径时不会把 APRS/I2S 的 FM 音频一并切断。
- APRS 接收工作线程（`OpMode_FM.cpp`）仍打开 `SOURCE_RTX → SINK_MCU` 路径来
  维持上述 C6000 音频使能，但不再启动 ADC 音频流；`APRS?` 中 `stream=-1` 是
  正常现象。它改用新增的 I2S3 接收驱动：
  - `platform/drivers/baseband/I2sRx_UV3x0.h/.cpp`：I2S3 从机接收（PA15/PC10/
    PC12，Philips 16-bit、32-bit 帧、CPOL 高），DMA1 Stream 0 循环缓冲
    1920 个半字（2 × 60 ms），每块取 480 个左声道 8 kHz 单声道样本。
  - 工作线程把 8 kHz 线性重采样为 9.6 kHz（每 5 个输入样本产生 6 个输出样本），
    再送入现有 `AprsRx` 解调器；解出的原始 AX.25 帧继续经回调转发给 KISS。
- C6000 输出全幅 FM 鉴频噪声（无信号约 ±32767）属于未静噪的 FM 音频正常
  现象，APRS 的载波检测和 CRC 会过滤掉；实测不会产生误包。
- 没有信号/静噪关闭不会阻塞 APRS 线程，弱信号 APRS 仍可尝试解码；如果将来
  需要降低空闲 CPU 开销，可在工作线程采样侧加 RSSI 静噪门限，但不要依赖 MCU
  ADC 音频路径。

相关实现文件：

- `openrtx/include/protocols/APRS/kiss_tnc.h`
- `openrtx/src/protocols/APRS/kiss_tnc.c`（固定队列和活动状态）
- `openrtx/src/core/aprs_debug.cpp`（VCOM 模式切换、KISS 帧解析/转义）
- `openrtx/src/rtx/OpMode_FM.cpp`（I2S APRS 接收、重采样、接收帧回调、KISS 发射）
- `platform/drivers/baseband/I2sRx_UV3x0.cpp` / `.h`（I2S3 接收驱动）
- `platform/drivers/baseband/HR_C6000_UV3x0.cpp`（FM RX 与 codec 配置）
- `platform/drivers/baseband/radio_UV3x0.cpp`（AF 输出/馈通寄存器）
- `platform/drivers/audio/audio_MDx.cpp`（AF 输出路径引用计数）
- `openrtx/include/protocols/APRS/Ax25Frame.hpp` / `.cpp`
  （`ax25EncodeFrame()`：任意 AX.25 原始帧 → HDLC 位流）
- `openrtx/include/protocols/APRS/AprsRx.hpp` / `.cpp`（原始帧回调）
- `openrtx/include/core/settings.h`、`openrtx/src/core/state.c`、
  `openrtx/include/ui/ui_default.h`、`openrtx/src/ui/default/ui.c`、
  `openrtx/src/ui/default/ui_menu.c`（设置和 APRS 菜单）
- `scripts/aprs_kiss.py`（PC 端自包含 KISS 收发测试脚本）
- `scripts/aprs_kiss_gui.py`（Windows/Linux Tkinter 图形验证工具）

## 4. KISS 协议行为

串口参数沿用 USB VCOM：115200 8N1（USB CDC 虚拟串口，波特率不改变 USB 传输）。

- 帧格式：`FEND=0xC0` 帧界，`FESC=0xDB` 转义；转义后 `0xDC=FEND`、
  `0xDD=FESC`。
- 命令字节：仅处理端口 0 的数据帧 `0x00`；其他 KISS 命令（TXDELAY、P、SLOT、
  TXTAIL、FULLDUPLEX 等）被忽略。KISS 数据负载是**不含 FCS 的原始 AX.25 帧**，
  帧长上限 314 字节。
- 方向 1（电脑 → 电台）：KISS 数据帧进入发送队列（深度 2），由 FM 模式当前
  信道的 APRS 发射状态机发送。固件给帧追加 FCS、HDLC 标志和位填充，再用
  `toneGen_afskStart` 产生 AFSK1200 音频并键控发射。使用 64 个前导 flag，发射
  期间用户按 PTT 仍会抢占/中止发射。电台必须处于 FM 模式并调到 APRS 频率。
- 方向 2（电台 → 电脑）：`AprsRx` 在 CRC 校验通过后，对**每一个有效 AX.25
  帧**调用原始帧回调（不仅限能解析为 APRS 的帧），回调去掉 2 字节 FCS 后放入
  KISS 接收队列（深度 2），由 USB 调试线程转义并写入 VCOM。开启 `KISS Port`
  时，即使 `RX Decode` 开关为 Off，FM 接收的 APRS 解码工作线程也会保持运行。
- 队列满、帧过长、转义错误或串口写入失败时丢弃对应帧；当前没有流控。
- 无 KISS 的按键路径、APRS 状态/位置信标、语音提示和设置系统保持原逻辑。

## 5. PC 侧使用与自测

开启电台 `KISS Port` 并进入 FM 模式后，可用任意标准 KISS APRS 软件，也可用
`scripts/aprs_kiss.py`（只依赖 `pyserial`，AX.25 构帧和 CRC 已内置）：

```powershell
# 发送一个测试 APRS 状态帧后立即退出
python scripts\aprs_kiss.py COM8 --send --no-listen --source BA7OGJ-9 --info ">OpenRTX KISS test"

# 监听 60 秒并打印收到的 AX.25 帧
python scripts\aprs_kiss.py COM8 --seconds 60

# 先发一帧再监听 30 秒
python scripts\aprs_kiss.py COM8 --send --seconds 30
```

Windows/Linux 图形界面（同一个 Tkinter 脚本，串口只依赖 `pyserial`；Linux 还需
安装系统 Tk 包）。Windows（PowerShell）：

```powershell
python scripts\aprs_kiss_gui.py
```

1. 串口下拉框优先列出电台的 STM32 CDC 端口（`0483:5740`），也允许直接输入端口名
   （Windows 如 `COM8`，Linux 如 `/dev/ttyACM0`）；波特率保持 115200，点击“连接”。
2. 在“APRS UI 帧”中填写源呼号、目的、路径和信息，点击“发送 APRS 帧”；也可以把
   **不含 FCS** 的原始 AX.25 帧 HEX 粘到原始帧框中发送。
3. 收到的帧按源/目的/路径/信息显示在日志表中，选中一行可查看 KISS 原始帧和
   AX.25 载荷 HEX。发送后按钮会按预估发射时间短暂禁用，避免连续点击填满电台
   深度为 2 的发送队列。状态栏显示 TX/RX/错误计数。
4. 电台要求同上：FM 模式、调到 APRS 频率、`KISS Port = On`。插拔电台后点“刷新”。

### Linux 运行

Debian/Ubuntu 安装依赖并运行：

```bash
sudo apt install python3-tk python3-serial
python3 scripts/aprs_kiss_gui.py
```

Fedora 可用 `sudo dnf install python3-tkinter python3-pyserial`，Arch 可用
`sudo pacman -S tk python-pyserial`；若用 pip 安装 pyserial，则只安装对应的 Tk
包后执行 `python3 -m pip install pyserial`。

Linux 下电台的 CDC ACM 串口通常是 `/dev/ttyACM0`，也可在可编辑的串口下拉框中
直接输入 `/dev/serial/by-id/...` 路径；连接、发送、接收和查看详情的步骤与
Windows 相同。若打开串口提示权限不足，运行 `sudo usermod -aG dialout $USER`
后重新登录（或用下文的 udev 规则），并检查设备权限；若提示设备忙，关闭正在占用
串口的程序（如 `aprs_debug.py`），并确认 ModemManager 未在探测该端口。

可选 udev 规则：授予当前本地登录用户访问权限，并让 ModemManager 忽略该 KISS
串口，避免探测占用导致串口忙。

```bash
sudo cp scripts/99-aetherdx-kiss.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
# 重新插拔电台
```

该规则使用 systemd-logind 的 `uaccess`；若系统未使用 `uaccess`，可改用
`dialout` 组（`sudo usermod -aG dialout $USER`，重新登录）。电台要求不变：
FM 模式、`APRS → Settings → KISS Port = On`。

脚本默认 `dest=APRS`、`path=WIDE1-1`；`--path ""` 可直接发送。实测监听输出示例
（对端为运行 TA1JS APRS 固件的 UV-K5）：

```text
Opened COM8 at 115200 baud
RX AX.25 39 bytes: BA7OGJ > APDR16* via WIDE1-1 ':BA7OGJ   :ack57'
RX AX.25 41 bytes: BA7OGJ > APDR16* via WIDE1-1 ':BA7OGJ   :dkEK{58'
RX AX.25 39 bytes: BA7OGJ > APDR16* via WIDE1-1 ':BA7OGJ   :ack58'
```

调试时注意：

- KISS 开启后串口不再响应 `APRS?`，不要把 `aprs_debug.py` 和 KISS 模式混用。
- 若 PC 发帧后电台没有发射，先确认当前是 FM 模式且处于 RX、没有用户 PTT，
  并检查天线/频率；KISS 队列中的帧在电台切回 FM RX 后会继续发送。
- 若收不到电台转发，确认电台在 FM RX 且频率正确；KISS 模式下 `RX Decode`
  会被强制要求开启，且 I2S 音频路径依赖 C6000 处于 FM 模式。
- `APRS?` 调试快照里 `stream=-1`（无 ADC 音频流）、`path=1`（C6000 AF 通路
  已打开）、`samples`/`blocks` 持续增长即表示 I2S 接收正常。

## 6. 验证状态

- 软件侧（2026-12-16）：
  - 主机单元测试：`DMR Protocol Test`、`APRS AX.25 and AFSK Test`、
    `APRS RX Decoder Test` 3/3 通过。
  - ARM 构建：MD-3x0、MD-UV3x0（含/不含 DMR）、GD-77、DM-1801、MD-9600、
    Module17、CS7000、DM-1701 全部构建通过。
  - 格式检查：改动涉及的 clang-format 排除文件保持原状，其余已格式化。
- 实机侧（MD-UV380，2026-12-16）：
  - 电脑 → 电台 KISS 发射：电台进入发射状态，UV-K5（TA1JS APRS 固件）收到
    UV380 的数据包。
  - 电台 → 电脑 KISS 接收：I2S 接收版下 `APRS?` 显示 `samples`/`blocks` 随
    接收增长，解出 2 条来自 UV-K5 的有效 APRS 报文（`last_source=BA7OGJ`，
    `last_info=':BA7OGJ   :ack53'` 等）；`scripts/aprs_kiss.py COM8 --seconds 60`
    连续打印 6 个有效 `RX AX.25` 帧（见第 5 节示例）。
  - 此前 ADC2 采样路径的 DMA 错误（缓冲区在 CCM）已修复，但 MD-UV380 的 FM
    接收音频实际改走 I2S3；ADC 路径不再用于 UV380 的 APRS 接收。
- 本文件不改变 AMBE donor 本地使用边界；无 DMR 镜像不含 donor。
