<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
SPDX-License-Identifier: GPL-3.0-or-later
-->

# DMR 接收引擎 USB VCOM 调试接口

适用对象：TYT MD-UV380（`CONFIG_DMR`）上的 AetherDX 只收 DMR 引擎。
接口复用现有 APRS 调试线程和 USB VCOM，不额外创建串口读取线程。

## 1. 前提与连接

- 固件开启 `CONFIG_APRS` / `CONFIG_APRS_DEBUG` 时，`aprs_debug.cpp` 中的调试线程会
  轮询 VCOM；MD-UV380 同时定义了 `CONFIG_DMR`，因此支持 DMR 命令。
- 串口参数：**115200 8N1**（8 数据位、无校验、1 停止位）。
- 主机命令不需要行结束符；固件按 `\r` 或 `\n` 切分命令行。
- 所有响应以 `DMR ` 为前缀，行尾为 CRLF（`\r\n`），由现有 VCOM 写路径按
  64 字节 USB CDC 包发送。
- **DMR 引擎必须在 DMR OpMode 下处于活动状态**（电台当前信道/模式切到 DMR，
  且引擎已启动），才能看到同步、呼叫和计数变化。在其他模式下仍可发送 `DMR?`
  查询，但通常会看到 `running=0`、计数器不增长。

## 2. 命令

| 命令 | 行为 |
| --- | --- |
| `DMR?` | 输出一帧 DMR 状态快照，最后一行固定为 `DMR end=1` |
| `DMRRST` | 调用 `dmrEngineResetStats()` 清空 DMR 引擎统计和最近呼叫信息，然后输出 `DMR rst=1` |
| 其他 `DMR*` | 输出 `DMR err=unknown` |

`APRS?`、`APRSRST` 和未知 `APRS*` 的行为保持不变；本次未改动 APRS 快照字段与
重置逻辑。

## 3. 快照字段

`DMR?` 依次输出以下行（每次一行，`key=value`）：

| 字段 | 来源/含义 |
| --- | --- |
| `fw` | 固件版本字符串 `aetherdxVersion`（与 APRS 快照的 `fw=` 相同） |
| `op_status` | RTX 运行状态：`OFF`、`RX`、`TX` 或 `UNKNOWN` |
| `op_mode` | RTX 当前模式：`NONE`、`FM`、`DMR`、`M17` 或 `UNKNOWN` |
| `running` | DMR 引擎已启动且处于活动状态，1/0 |
| `synced` | 时隙已锁定，或最近 1 秒内收到 CRC 有效帧，1/0（M1 不按色码过滤，实际色码见 `color_code`） |
| `call_valid` | 最近捕获的 LC 可用，1/0 |
| `call_active` | 当前有呼叫进行中，1/0 |
| `call_type` | 呼叫类型：`NONE`、`GROUP`（组呼）、`PRIVATE`（私呼）、`ALL`（全呼）或 `UNKNOWN` |
| `color_code` | 接收到的 DMR 色码，0–15 |
| `time_slot` | 接收到的时隙，1 或 2 |
| `src` | 最近 LC 中的源 DMR ID，十进制 |
| `dst` | 目的 DMR ID/组呼 ID，十进制 |
| `lc` | 12 字节原始链路控制字的 24 位小写十六进制字符串（`call_valid=0` 时可能全为 0） |
| `ts_count` | 已处理的 C6000 时隙中断计数 |
| `sys_count` | 已处理的 C6000 系统中断计数 |
| `lc_count` | 捕获到的有效 LC 字数 |
| `crc_errors` | 因 CRC 错误被丢弃的接收帧数 |
| `sync_errors` | 观察到的时隙同步错误数 |
| `last_update_ms` | 最近一次状态更新的毫秒时间戳 |

快照示例：

```text
DMR fw=v0.5.0 12345678
DMR op_status=RX
DMR op_mode=DMR
DMR running=1
DMR synced=1
DMR call_valid=1
DMR call_active=0
DMR call_type=GROUP
DMR color_code=1
DMR time_slot=1
DMR src=3100001
DMR dst=91
DMR lc=00000000002f460800000000
DMR ts_count=1200
DMR sys_count=2400
DMR lc_count=8
DMR crc_errors=0
DMR sync_errors=0
DMR last_update_ms=123456
DMR end=1
```

## 4. 主机脚本

依赖 `pyserial`（`python -m pip install pyserial`）。在仓库根目录运行：

```powershell
# 发送 DMR?，打印完整快照
python scripts\dmr_debug.py COM5

# 发送 DMRRST，清除统计和呼叫信息
python scripts\dmr_debug.py COM5 --rst

# Linux
python3 scripts/dmr_debug.py /dev/ttyACM0

# 自定义超时或命令
python scripts\dmr_debug.py COM5 --timeout 5 --command "DMR?"
```

脚本默认以 115200 8N1 打开串口，发送命令后逐行打印响应，遇到
`DMR end=1`、`DMR rst=1`、`DMR err=...` 或 AetherDX 提示符时结束。

### 4.1 实时轮询与日志（主机侧）

固件目前没有事件推送；实时日志由主机脚本周期性发送 `DMR?` 实现，不需要
重新编译或刷写固件。每个周期打印一行摘要，`--log` 则把完整快照按 JSONL
（每行一个 JSON 对象，带本地 ISO 时间戳）写入文件并立即刷新。

```powershell
# 每 0.25 秒轮询，Ctrl+C 结束
python scripts\dmr_debug.py COM8 --watch

# 200 ms 轮询并记录 JSONL
python scripts\dmr_debug.py COM8 --watch --interval 0.2 --log dmr.log

# 先清零，再开始连续记录
python scripts\dmr_debug.py COM8 --rst --watch --log dmr.log

# 只取 N 个快照
python scripts\dmr_debug.py COM8 --watch --count 10
```

- `--watch` 时只轮询 `DMR?`，不能同时指定其他 `--command`；`--rst` 是例外，
  它会先发送一次 `DMRRST`。
- `--log FILE` 每次运行覆盖该文件；JSONL 字段与 `DMR?` 的键相同，数值字段
  （`running`、`synced`、`src`、`dst`、`ts_count`、`sys_count`、`lc_count` 等）
  写成数字，`lc` 保持 24 位十六进制字符串。
- 控制台摘要包含 `mode=模式/状态`、`run`、`sync`、`valid`、`active`、`type`、
  `cc`、`ts`、`src`、`dst`、`lc`（LC 计数）、`ts_int`、`sys_int`、`crc`、`syncerr`。
- 这是**快照轮询**日志，不是逐帧硬件事件流：如果两次轮询之间发生过简短
  事件，只能从累计计数和最后一次 LC 看出变化；需要逐帧事件队列时可以再在
  固件里增加推送。

### 推荐调试流程

1. 电台切到 DMR 模式并让接收引擎运行。
2. `python scripts\dmr_debug.py COM5 --rst` 清零基线。
3. 让对端发送 DMR 信号，观察 `running`、`synced`、`lc_count`、`ts_count`、
   `sys_count` 是否增长，以及 `crc_errors`、`sync_errors` 是否异常增加。
4. 对端发起呼叫后执行 `python scripts\dmr_debug.py COM5`，检查
   `call_valid`、`call_active`、`call_type`、`color_code`、`time_slot`、
   `src`、`dst` 和 `lc`。
5. 若 `running=0`，先确认电台确实处于 DMR OpMode 且引擎已启动；若 `synced=0`
   且 `lc_count` 不增长，重点检查 C6000 中断、色码/时隙配置和射频接收链路。

## 5. 实现位置

- 固件：`openrtx/src/core/aprs_debug.cpp`（`#ifdef CONFIG_DMR` 包住 DMR 命令、
  字段格式化与 `interfaces/dmr.h` 引用）
- 调试线程声明注释：`openrtx/include/core/aprs_debug.h`（仅更新命令说明）
- 接口声明：`openrtx/include/interfaces/dmr.h`（未修改）
- 主机脚本：`scripts/dmr_debug.py`
- APRS 调试接口仍为 `APRS?` / `APRSRST`，脚本 `scripts/aprs_debug.py` 未修改。
