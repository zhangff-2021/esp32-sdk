# P2 直连 Dispatch 凭据安全边界

## 最终方案基线

设备预进 LiveKit room 并发布 Opus 静音热轨。真实 WakeNet 唤醒后，设备本地生成
`wake_id/trace_id`，直接调用 LiveKit `CreateDispatch` 到当前 room，随后切 `LIVE`
并开始真实 mic 上行。设备不等待 `agent_ready`；首句可能丢是已接受取舍，不做缓存回放。

## 凭据边界

设备直连 `CreateDispatch` 只能使用受限专用凭据：

- 只允许固定 room 与固定 agent；当前默认允许 room 为 `room-a`，agent 为 `frontdesk`。
- 禁止通用房间、全局 API 操作与管理员级 LiveKit API Secret。
- 凭据必须可轮换、可撤销；轮换通过更新设备配置并重启生效，旧值不再被接受。
- 日志与遥测只记录 `dispatch_id`、`trace_id`、结果码、耗时；不记录 JWT、API Secret、鉴权头或完整 payload。

## PoC 与生产边界

如果无法提供受限凭据，设备直连 dispatch 只能作为 PoC，不能标为生产完成。
管理员 API Secret 不能复用为设备 dispatch 凭据，只能用于离线/服务端配置生成受限凭据，
不允许下发到设备或写入源码。

## 轮换与撤销

凭据轮换步骤：

1. 在服务端生成新的受限 dispatch 凭据，保持 room/agent 白名单不变或同步更新白名单。
2. 更新设备配置中的受限凭据字段并重启设备。
3. 撤销旧凭据，确认旧凭据调用被拒绝。
4. 用新凭据验证一次允许 room/agent 的 dispatch；用范围外 room/agent 验证拒绝。

撤销后，旧凭据必须立即失效；新凭据恢复 dispatch 能力。完整凭据值不得进入日志。
