# P2 直连 Dispatch 日志与指标契约

本契约冻结设备直连 dispatch 方案的字段、阶段名、时间源、脱敏规则和运维字段。
33/34/35/36/25/38b/39 必须引用本契约，不再临时新增同义字段。

## Trace and dispatch fields

- `trace_id`: 全链路关联标识，由设备 wake 时生成。
- `wake_id`: 本轮唤醒标识，去重键组成部分。
- `device_id`: 设备标识，去重键组成部分。
- `room`: LiveKit room，去重键组成部分。
- `identity`: 设备在 room 中的稳定身份。
- `dispatch_id`: `CreateDispatch` 返回的 dispatch 标识。
- `job_id`: agent job 标识；job_id may be unavailable when CreateDispatch returns，可得时再记录，不作为 `CreateDispatch` 立即返回要求。
- `agent_identity`: 实际入房 agent 身份，用于观测与审计。
- `dispatch_result`: SUCCESS/TIMEOUT/FAILED/DUPLICATE/REJECTED 等结果码。
- `failure_reason`: 失败归因，禁止写完整鉴权信息。

## Stage metrics

- `WAKE_TO_CREATE_DISPATCH`: wake → CreateDispatch 返回。
- `CREATE_DISPATCH_TO_AGENT_JOINED`: CreateDispatch → agent 入房。
- `AGENT_JOINED_TO_FIRST_UPLINK`: agent 入房 → 首帧设备音频被收到。
- `WAKE_TO_LIVE`: wake → capturer 切 LIVE。
- `WAKE_TO_FIRST_RESPONSE`: wake → 首响。

设备 wake 后不等待 agent_ready 才切 LIVE；首句可能丢是已接受取舍，不做缓存回放。

## Time sources

- Device-side measurements use device monotonic clock.
- Server-side dispatch/join/model events use server time.
- do not subtract device and server wall clocks; 跨端日志只做关联，不直接相减。

## Operational fields

- `duplicate_wake`: 重复 wake 次数。
- `dedupe_hit`: 去重命中次数，幂等键为 `device_id + wake_id + room`。
- `retry_count`: CreateDispatch 有限重试次数。
- `timeout_ms`: CreateDispatch/agent 入房等超时阈值或实际超时耗时。
- `token_remaining_s`: token 剩余有效期；只记录数值，不记录 JWT。
- `reconnect_count`: signaling/Wi-Fi 重连次数。
- `wifi_rssi`: Wi-Fi RSSI。
- `internal_free`: 内部 RAM 空闲。
- `psram_free`: PSRAM 空闲。
- `stack_high_water`: 关键任务栈 high-water mark。

## Redaction

只允许记录上述字段与结果码。JWT、API Secret、鉴权头、完整 token payload、完整请求体不得进入日志或遥测。

## agent_ready semantics

agent_ready is observability only. It does not gate SILENT to LIVE.

日志必须能区分：

- `agent_joined`: agent 已进入 room。
- `model_ready`: 模型已准备好接收/处理音频。

设备切 LIVE 只由本地 wake + dispatch 调用触发，不等待 canonical ready RPC。
