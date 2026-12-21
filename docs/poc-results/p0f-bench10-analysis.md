# 10 次连续冷启动连接耗时统计

## 方法

- 固件：`p0_minimal`，ESP-IDF 6.1，LiveKit ESP32 SDK v0.3.13，`CONFIG_LK_BENCHMARK=y`。
- 设备：ESP32-S3，COM6，16MB Flash / 16MB PSRAM。
- 服务器：114 的 LiveKit（`wss://119.29.215.114`）。
- 鉴权：工作台 `/api/workbench/calls/token` 签发的 10 分钟 JWT，写入本地未跟踪 `main/token_local.h`。
- 操作：连续硬复位 10 次，每次抓 16 秒串口，日志见 `docs/poc-results/run-01.log` … `run-10.log`；结构化解析见 `docs/poc-results/p0f-bench10-parsed.json`。
- 耗时统一从日志里的 ESP-IDF uptime（`I (ms)`）计算，而不是 SDK 的墙钟 benchmark 值。

## 样本有效性

- 10 次里 **9 次成功连上**，`run-08` 未连接。
- `run-08` 在日志中出现两次启动过程，且 I2C/I2S 初始化失败（`i2c.master: this port has not been initialized`、`ES8311: Open fail`、`ES7210: Open fail`），判断为串口开关/复位脉冲造成的二次启动污染，不作为连接耗时样本。
- `run-01` 的 signaling benchmark 输出 `18446744073709521559ms`，这是 `gettimeofday()` 墙钟回绕的异常值；分段统计使用 uptime 时间戳，不受影响。

## 分段统计（有效样本 n=9，单位 ms）

| 阶段 | min | p50 | p95 | max | 说明 |
|---|---:|---:|---:|---:|---|
| 启动 → 开始连 WiFi | 4750 | 4750 | 4760 | 4766 | 固定开销：boot、初始化、media/codec 初始化 |
| 开始连 WiFi → 拿到 IP | 1621 | 1703 | 3959 | 4166 | 含 scan/auth/DHCP；长尾明显 |
| WiFi assoc → 拿到 IP | 1509 | 1567 | 3860 | 4063 | DHCP/网络层长尾 |
| 开始连 LiveKit → TLS 证书校验完成 | 1910 | 1919 | 1967 | 1985 | WSS/TLS 握手主体 |
| 证书校验完成 → signaling Connected | 745 | 788 | 805 | 807 | websocket handshake + join 响应 |
| 开始连 LiveKit → signaling Connected | 2656 | 2705 | 2761 | 2773 | SDK 的 signaling benchmark 同量级（异常样本除外） |
| signaling Connected → peer 启动 | 4 | 5 | 5 | 5 | SRTP 初始化 |
| peer 启动 → ICE 连通 | 1463 | 1476 | 1500 | 1501 | STUN/candidate/ICE |
| ICE 连通 → DTLS 完成 | 537 | 556 | 571 | 573 | DTLS 握手 |
| DTLS 完成 → publisher peer Connected | 110 | 124 | 150 | 153 | SCTP/DCEP/DataChannel |
| publisher peer Connected → Room Connected | 29 | 33 | 35 | 35 | 状态回调 |
| **开始连 LiveKit → Room Connected** | **4857** | **4905** | **4988** | **5007** | 冷连接主指标 |
| 启动 → Room Connected | 11263 | 11429 | 13605 | 13789 | 含固定启动与 WiFi |

## 结论

1. **LiveKit 冷连接很稳定：p50 4.905s，p95 4.988s。** 从发起 WSS 到 Room Connected，9 次非常一致，最大值 5.007s。
2. **主要耗时是 TLS 和 WebRTC peer：** TLS 到证书校验约 1.9s，signaling 合计约 2.7s；PeerConnection 从启动到连接约 2.2s（ICE 1.48s + DTLS 0.56s + SCTP 0.12s）。
3. **总启动时间的长尾来自 WiFi：** 启动到开始 WiFi 固定约 4.75s；WiFi 拿到 IP 的中位数 1.7s，但 p95 接近 4s。若目标体验是“唤醒即连”，WiFi 冷启动必须避免或常连。
4. **SDK benchmark 不宜作为唯一指标：** `run-01` 出现 `18446744073709521559ms`，说明 `gettimeofday()` 在 SNTP/校时场景下会回绕；建议后续改 `esp_timer_get_time()` 用单调时钟。

## 后续建议

- 若走“唤醒即建连”方案：Room Connected p95 约 5s，再加 agent dispatch/ready 基本不可能达到 1–2s 体验；必须配合 UI 等待态，或保留短时预连接/快速重连窗口。
- 下一步若要专门测 WiFi 重连：固定同一 AP、记录从 `network_connect: Connecting WiFi` 到 `sta ip` 的时间，至少 20 次，区分 AP 信号强度（RSSI）与 DHCP 长尾。
