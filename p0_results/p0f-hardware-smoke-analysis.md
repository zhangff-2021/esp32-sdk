# P0-5 实板冒烟结果（工单 07）

**结论：通过。** 最小工程使用静态预生成 JWT，在 ESP32-S3 实板上成功连上 114 上的 LiveKit 服务器，日志出现 `Room state changed: Connected`。

## 验证环境

| 项 | 值 |
|---|---|
| 开发板 | ESP32-S3（QFN56 rev v0.2，240MHz） |
| MAC | `b4:3a:45:16:32:e0` |
| Flash / PSRAM | 16MB / 16MB（实板 esptool 识别为 Embedded PSRAM 16MB） |
| SDK | LiveKit ESP32 SDK v0.3.13（`components/livekit` 相对上游 `dcb6a57` 未改） |
| IDF | ESP-IDF v6.1 |
| 配置 | `CONFIG_LK_BENCHMARK=y`，Opus 16k mono，3MB app 分区（设备分区表） |
| 服务器 | `wss://119.29.215.114`（经 nginx `/rtc` 反代到 LiveKit） |
| 房间 / agent | 工作台 `frontdesk` 派生的测试房间（房间名不写入日志） |
| 鉴权 | 静态预生成 JWT（10 分钟 TTL，由工作台 `/api/workbench/calls/token` 签发；未入库，日志中无 token） |

设备侧未接入 MQTT、设备 Token 握手、dispatch metadata 解析或 agent_ready 门控；设备侧只改 PoC 工程，未改正式设备工程，未改 114 平台容器。需要说明的是，本次 JWT 复用了工作台的 `/api/workbench/calls/token`，该接口在服务端会创建房间并派发 `frontdesk`（带工作台 metadata），因此这不是“房间里完全没有 agent/dispatch”的隔离测试；设备固件本身不读取或依赖这些 metadata。

## 实测结果

| 指标 | 数值 | 说明 |
|---|---|---|
| WiFi 连接完成 | uptime 6568 ms | `sta ip: 192.168.6.218` |
| 发起 Room 连接 | uptime 6601 ms | `Room state changed: Connecting` |
| signaling 连接耗时 | **3431 ms** | `[BENCH] Connected in 3431ms` |
| publisher PeerConnection 耗时 | **1570 ms** | `[BENCH] Connected in 1570ms`（含 ICE/DTLS/DataChannel） |
| Room 进入 Connected | uptime 11464 ms | `Room state changed: Connected` |
| 内存（WiFi 连上后） | internal free 103903 B / largest 86016 B；PSRAM free 14472620 B / largest 14417920 B | `[MEM] after_wifi_connect` |
| 内存（Room Connected 后） | internal free 79331 B / largest 63488 B；PSRAM free 13421204 B / largest 13369344 B | `[MEM] connected` |

完整原始串口日志见 `p0_results/p0f-hardware-smoke-raw.log`；去掉重复 `AGENT: Send binding response` 行并附加指标摘要的摘录见 `p0_results/p0f-hardware-smoke.log`；构建日志见 `p0_results/p0f-build.log`；烧录日志见 `p0_results/p0f-flash.log`。

## 观察与风险

1. **订阅端 PeerConnection 未出现在日志中。** signaling URL 带 `auto_subscribe=false`，本次只观察到 publisher peer 建连；P0 验收只要求 Room Connected 与 signaling/peer 建连耗时，已满足。P1 接音频时需验证远端 track 发布后的订阅端建连与首包时间。
2. **模型分区告警。** 日志出现 `MODEL_LOADER: Can not find model in partition table` 与 `AUD_AEC_SRC: No model to load`，AFE 回退为 `1MIC_V251128` 且无 wakenet。P0 连接验证不受影响，但 P1 必须确认 `model` 分区类型/偏移与 `srmodels.bin` 烧录内容匹配，否则现有 WakeNet/AEC 不可用。
3. **app 分区余量紧张。** 3MB app 分区构建时提示 `smallest app partition is nearly full (5% free space left)`，与工单 05 的结论一致：正式接入需要裁剪（移除旧 ACOS 链路的 micro-opus）或重排分区。
4. **真实占用一个 agent job。** 工作台 token 接口会创建房间并派发 `frontdesk`，设备连上后会真实建立 agent 会话；冒烟完成后已将设备停在下载模式以断开连接。
5. **设备当前运行 PoC 固件。** 正式设备固件已被覆盖；恢复时需重新烧录 `H:\esp\d3-preconnect-clean` 的构建产物。
6. **benchmark 编译告警。** 打开 `CONFIG_LK_BENCHMARK=y` 后，SDK 内 `int64_t - int64_t` 传给 `PRIu64` 在 IDF 6.1 下触发 `-Werror=sign-conversion`。PoC 在工程级 `CMakeLists.txt` 加 `-Wno-error=sign-conversion` 绕过，未改 SDK C 源码；上游修复建议把差值显式转成 `uint64_t`。

## 复现方式

1. 在 `p0_projects/p0_minimal/sdkconfig` 中设置 `CONFIG_LK_EXAMPLE_USE_PREGENERATED=y`、`CONFIG_LK_BENCHMARK=y`、WiFi 与 `CONFIG_LK_EXAMPLE_SERVER_URL="wss://119.29.215.114"`。
2. 在未跟踪的 `main/token_local.h` 写入 `LOCAL_LK_SERVER_URL` 与 `LOCAL_LK_TOKEN`（或通过 Kconfig 配置 `CONFIG_LK_EXAMPLE_TOKEN`）。
3. `idf.py -C p0_projects/p0_minimal -p COM6 flash`，然后从 COM6 以 115200 抓取串口日志。
