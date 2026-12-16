# AetherDX
## 基于 OpenRTX 的模块化开源电台固件

>目前项目在积极开发当中，笔者学业繁忙加上身体状态导致项目现在以半成品的形式发布出来
AetherDX 是基于 [OpenRTX](https://openrtx.org) 的开源数字/模拟业余无线电固件分支，
当前主要面向 **TYT MD-UV380 / MD-UV390** 手持电台，在保留 OpenRTX 模块化设计的基础上，
围绕 UV380 增加了 APRS、主题切换以及更适合中文用户的界面与设置改进。

> 本项目是 OpenRTX 的衍生作品，原始 OpenRTX 开发者与贡献者的署名和 GPL 许可证保持不变。
> 上游文档请访问 [openrtx.org](https://openrtx.org)；受支持设备及其功能见
> [Development Status](https://openrtx.org/#/dev_status?id=current-support) 页面。

## AetherDX 固件特色

### APRS（自动位置报告系统）

- **APRS 发射**：使用 AFSK 1200 baud、AX.25 UI 帧发送位置报和状态报，
  有 GPS 定位时自动发送位置，无定位时自动回退为状态文本。
- **完整的 APRS 设置**：在菜单中选择 APRS 页面，可设置呼号、SSID、信标注释/状态文本、
  自动信标周期（关闭/1/2/5/10/30 分钟）、digipeater 路径（Direct/WIDE1-1/WIDE1-1,WIDE2-1），
  并可开关 APRS 接收解码、一键立即发送信标。
- **APRS 接收解码**：内置 9600 Hz 采样的 AFSK1200 解调器、符号时钟恢复、
  HDLC 标志/去比特填充、AX.25 FCS 校验以及 APRS 位置/状态报文解析，
  可在无线电接收时解码周围电台的 APRS 报文并查看最近收到的报文。
- **GPS 集成**：读取并显示 GPS 定位状态，位置信标直接使用实时经纬度。
- **KISS TNC**：USB VCOM 可作为标准 KISS 设备接入电脑，用于 AX.25/APRS
  网关等应用；主机端提供命令行、Windows/Linux 图形界面和 Linux udev 规则。

### 界面与主题

- **主题切换**：内置“经典”和“蓝粉白（Aether BWP）”两套配色主题，
  在“设置 → 显示 → 主题”中切换，设置掉电保存。
  蓝粉白主题使用浅蓝 `#5BCEFA`、粉红 `#F5A9B8` 与白色 `#FFFFFF`。
- **AetherDX 启动与关于页面**：顶部显示 `AetherDX for UV380` 与呼号，
  底部保留 OpenRTX 原作者名单。
- **发射/APRS 页面**：显示频率、工作模式、GPS 定位状态、电量与信号强度等信息。
- **快捷操作**：按住 FUNC 键旋转信道旋钮可快速调节静噪等级。

### 其他改进

- **功率细分**：在 `Radio` 菜单和快捷菜单中选择 1.0 W 到 5.0 W 的 0.5 W 步进功率档位
  （1.0/1.5/2.0/2.5/3.0/3.5/4.0/4.5/5.0 W），沿用 UV380 原有校准和线性映射。
- 精简了 UV380 固件中暂不使用的 M17 相关代码，为 APRS 和界面功能腾出空间。
- 修复并完善 APRS 菜单、呼号输入与设置持久化逻辑。

## 项目简介

OpenRTX 是一个自由、开源的数字业余无线电设备固件项目，采用自顶向下的模块化设计，
注重灵活性、可维护性与性能。固件目前仍处于积极开发阶段，可能还没有覆盖所有预期功能，
我们非常欢迎贡献代码、反馈问题与参与测试！

本固件按 GPL-3.0-or-later 发布。详细的硬件与软件文档请访问
[openrtx.org](https://openrtx.org)。

## 获取固件

**警告：请先阅读下方的“免责声明”部分！**

OpenRTX 各受支持设备的预编译固件镜像可在
[上游发布页面](https://github.com/OpenRTX/OpenRTX/releases) 获取；刷写时可以使用原厂固件升级工具，
或者（仅限 TYT MD-3x0 与 MD-UV3x0 系列）使用 [radio_tool](https://github.com/v0l/radio_tool)
或 [dmr.tools](https://dmr.tools) 等网页刷写工具。

AetherDX 的固件源码与构建产物请以本仓库为准：
[BA7OGJ/AetherDX-UV380-OPENRTX](https://github.com/BA7OGJ/AetherDX-UV380-OPENRTX)。

在正式版本之间，OpenRTX 上游也会通过 master 分支的每日构建提供包含最新更新的预编译镜像：
- [Lilly DF5PMF 的页面](https://openrtx.schinken-radio.de/nightly/)
- [OpenRTX 每日构建页面](https://files.openrtx.org/nightly/)

关于如何为硬件编译 OpenRTX 固件以及在 Linux 上运行模拟器，请参阅上游网站的
[编译说明](https://openrtx.org/#/compiling) 页面。

## 开发资料

- [OpenGD77 代码解析](docs/aetherdx/OpenGD77-代码解析.md)：面向 AetherDX 的 OpenGD77
  只读代码分析、模块拆分与可借鉴点记录，供后续修改和移植时参考。
- [OpenGD77 功率设置解析](docs/aetherdx/OpenGD77-功率设置解析.md)：OpenGD77 功率档位、
  校准公式与 UV380 移植方案分析。

## 编译

固件使用 Meson 构建，Linux 模拟器与 ARM 交叉编译均支持：

```bash
# Linux 模拟器与单元测试
meson setup build_linux
meson compile -C build_linux openrtx_linux
meson test -C build_linux

# UV380 交叉编译（需要 arm-miosix-eabi 工具链）
export PATH=/opt/arm-miosix-eabi/bin:$PATH
meson setup build_cm4 --cross-file cross_cm4.txt
meson compile -C build_cm4 openrtx_mduv3x0
```

生成的固件镜像位于 `build_cm4/` 目录下。

## 烧录与使用

关于将固件刷入电台的详细步骤，请参阅上游的
[用户指南](https://openrtx.org/#/user_guide)，或查看 OpenRTX 网站与社区渠道。
刷写前请确认已备份电台原有数据；不同硬件版本与引导程序可能需要不同的刷写方式。

### 一键烧录（Debian / Linux）

在已安装 `radio_tool` 的 Debian/Linux 主机上，可以让电台进入 DFU 模式后执行：

```bash
./scripts/flash_uv380.sh                 # 烧写 build_cm4/openrtx_mduv3x0_wrap
./scripts/flash_uv380.sh --build         # 先重新编译，再烧写
./scripts/flash_uv380.sh -f <镜像文件>   # 烧写指定的 UV3X0 镜像
./scripts/flash_uv380.sh --dry-run       # 只检查镜像和 DFU 设备，不写入
```

脚本会校验 UV3X0 魔数、查找 `0483:df11` DFU 设备，并在需要时通过 `sudo`
重新执行以获取 USB 访问权限。远端 Debian 主机需要能直接看到电台的 USB
设备（例如通过 USB over IP / 虚拟机 USB 直通），并且已安装 `lsusb`
（`sudo apt install usbutils`）与
[radio_tool](https://github.com/v0l/radio_tool)。

> 只烧录时不需要 `meson` 或 ARM 交叉工具链。仓库中带有
> [firmware/openrtx_mduv3x0_wrap](firmware/openrtx_mduv3x0_wrap)；没有本地
> `build_cm4` 构建目录时脚本会自动使用它，也可以显式指定：
> `./scripts/flash_uv380.sh -f firmware/openrtx_mduv3x0_wrap`。
> `--build` 仅用于本机已安装 Meson 与 arm-miosix-eabi 工具链的情况。

## M17 支持

自 OpenRTX 0.3.3 版本起，上游固件提供了实验性的 M17 数字语音模式支持。
目前支持 M17 的电台列表见
[Development Status](https://openrtx.org/#/dev_status?id=modes) 页面，
使用 M17 所需的硬件改造说明见
[专门页面](https://openrtx.org/#/M17/m17?id=hardware-modifications)。

> 注意：当前 AetherDX 的 MD-UV380 固件为 APRS 等功能腾出空间，
> 默认未启用 M17 数字模式。上游 OpenRTX 仍完整保留 M17 支持。

## APRS 接收调试接口

MD-UV380 固件预留了通过 USB CDC（VCOM，`0483:5740`）读取 APRS 接收状态的
上位机调试接口。电台正常开机并连接 USB 后，Windows 上会出现一个 COM 端口，
Linux 上通常是 `/dev/ttyACM0`。

使用仓库自带脚本查询：

```bash
python scripts/aprs_debug.py COM5
python scripts/aprs_debug.py /dev/ttyACM0
python scripts/aprs_debug.py COM5 --rst   # 清空收信缓存和计数
```

串口参数为 115200 8N1。支持的文本命令（以换行结尾）：

- `APRS?`：返回多行 `APRS key=value` 快照，最后一行是 `APRS end=1`
- `APRSRST`：清空 APRS RX 收信缓存和调试计数

快照中常用字段：`aprs_en`（RX Decode 开关）、`op_status`、`want`（解码线程
请求）、`worker_started`、`stream`/`path`/`path_status`、`samples`/`blocks`
（接收样本和块计数）、`audio_min`/`audio_max`/`audio_rms`（最近一块音频电平）、
`carrier`、`decoded`、`store`、`rssi`、`squelch`、`last_source`、`last_info`。

没有收到包时，先连续查询几次，确认 `samples` 在增长、`stream>=0` 且
`audio_rms` 非零；如果 `samples` 不增长，问题在音频流/路径而不是 APRS 解码。
该接口会持续读取 VCOM 输入，调试期间不要同时使用 xmodem 或 M17 串口日志。

## KISS TNC 与上位机软件

将电台切到 FM 模式并调到 APRS 频率，在 `APRS → Settings → KISS Port` 中打开
KISS 端口后，USB VCOM（115200 8N1）即可作为 KISS TNC 使用。主机端工具：

- `scripts/aprs_kiss.py`：命令行收发工具和可复用的 KISS/AX.25 辅助函数；
- `scripts/aprs_kiss_gui.py`：Windows/Linux Tkinter 图形界面，支持发送 APRS UI
  帧和原始 AX.25 帧、查看接收日志及 KISS 原始帧详情；
- `scripts/99-aetherdx-kiss.rules`：Linux 串口访问和 ModemManager 忽略规则。

安装依赖、权限设置、KISS 协议行为和调试注意事项见
[APRS KISS 文档](docs/aetherdx/APRS-KISS与无DMR构建.md)。主机软件发布包可在
[Releases](https://github.com/BA7OGJ/AetherDX-UV380-OPENRTX/releases) 获取。

## 免责声明

本项目仅用于科研与业余无线电用途。对于因不当使用本代码而导致的未经授权的发射、
接收或任何专利侵权，我们不承担责任。

OpenRTX 与 AetherDX 固件均按“现状”提供，不附带任何明示或暗示的担保。
任何使用本仓库源码编译或从其他来源获得的二进制镜像进行刷机的行为，均由使用者自行承担风险。
我们会在发布前对设备代码进行测试，但无法保证完全不存在缺陷或潜在副作用。

## 联系方式

- 上游 OpenRTX 社区：访问 [M17 Reflector](https://m17.openrtx.org)，
  加入 Matrix 讨论室 [#openrtx_general:matrix.org](https://matrix.to/#/#openrtx_general:matrix.org)
  或 Matrix 空间 [#openrtx:matrix.org](https://matrix.to/#/#openrtx:matrix.org)，
  以及 [Discord 服务器](https://discord.gg/TbR2FVtMya)。
- AetherDX 项目问题与建议：请通过本仓库的 Issue 页面反馈。

## 捐赠

如需支持 OpenRTX 上游开发，可通过 [Liberapay](https://liberapay.com/OpenRTX/donate) 捐赠。
如果希望捐赠硬件以支持移植与开发，请查阅上游仓库的
[联系方式](https://github.com/OpenRTX/OpenRTX#contact)。

## 许可证

本软件以 GNU GPL v3（GPL-3.0-or-later）发布。

- minmea 以 WTFPL v2 发布。
- [QRCode](https://github.com/ricmoo/QRCode) 以 MIT 许可证发布。
- STM32F405 USB 驱动代码以 MCD-ST Liberty SW License Agreement V2 发布。
- uf2conf.py 及相关文件由 Microsoft Corporation 以 MIT 许可证发布。

## 致谢

OpenRTX 由以下开发者共同维护：

- Niccolò Izzo IU2KIN <n@izzo.sh>
- Silvano Seva IU2KWO <silseva@fastwebnet.it>
- Federico Amedeo Izzo IU2NUO <federico@izzo.pro>
- Frederik Saraci IU2NRO <frederik.saraci@gmail.com>

感谢以下社区贡献者的付出：

- Joseph Stephen VK7JS，实现了语音提示功能

本项目的实现离不开 Travis Goodspeed 以及
[md380tools](https://github.com/travisgoodspeed/md380tools) 贡献者所完成的大量逆向工程工作。

特别感谢 Roger Clark 和他发起的 [OpenGD77](https://github.com/open-ham/OpenGD77) 项目：
它不仅启发了 OpenRTX，也作为先驱为 GD77 系列电台提供了可运行的开源代码范例。

感谢 Wojciech Kaczmarski SP5WWP 与 [M17](https://m17project.org) 社区，
将自由协议带到了这些缺乏文档的硬件平台上。

同时感谢以下捐赠硬件的个人与组织：
- M17 Project
- laurivosandi
- smeegle5000

以及所有通过 [LiberaPay](https://liberapay.com/OpenRTX/donate) 捐赠的支持者。

## 翻译

欢迎通过 [Weblate](https://hosted.weblate.org/projects/openrtx/) 参与 OpenRTX 的社区翻译，
让 OpenRTX 更容易被更多人使用。Weblate 一直支持 OpenRTX 这样的自由开源项目。

[![Translation status](https://hosted.weblate.org/widget/openrtx/287x66-grey.png)](https://hosted.weblate.org/engage/openrtx/)

## 上机实测

以下为 MD-UV380（144.640 MHz NFM）上机测试照片，随实测持续补充。

<table>
  <tr>
    <td align="center">
      <img src="docs/aetherdx/images/3d54a11c97adad261bcc4bf8cd4bff16_720.jpg" width="260" alt="UV380 接收并显示 APRS 报文">
      <br>UV380 接收并显示 APRS 报文
    </td>
    <td align="center">
      <img src="docs/aetherdx/images/4d9e912a31acfefe38b0b92f04f6f47d.jpg" width="260" alt="APRS 接收设置界面">
      <br>APRS 接收设置界面（144.640 MHz NFM）
    </td>
    <td align="center">
      <img src="docs/aetherdx/images/72701a79b325c951c3ebccb52039cc45_720.jpg" width="260" alt="UV380 上机接收界面">
      <br>UV380 上机接收界面（144.640 MHz NFM）
    </td>
  </tr>
</table>

## 版本历史

> 后续每次改动在本节末尾按版本号追加记录。

### v0.5.0（2026-12-16）

- **2026-12-15**：初始化 AetherDX MD-UV380 分支；加入 APRS 发射、APRS 接收解码、
  APRS 设置菜单与 USB VCOM 调试接口；加入蓝粉白（Aether BWP）主题、
  0.5 W 步进发射功率、版本号启动页、时钟日期与 GPS 时间同步；
  加入 DMR 只收引擎、DMR USB 调试接口、DMR 语音接收试验及文档；
  加入一键 DFU 烧录脚本与预编译 UV380 镜像。
- **2026-12-16**：APRS 接收改由 HR_C6000 的 I2S3 8 kHz PCM 驱动，
  重采样到 9.6 kHz 后送入解调器，并修复 FM 接收音频与共享 AF 输出路径；
  新增可选 USB VCOM KISS TNC（APRS → Settings → KISS Port），支持电脑
  双向收发 AX.25 帧；新增 `-Ddmr_uv380=false` 无 DMR APRS 构建选项。
