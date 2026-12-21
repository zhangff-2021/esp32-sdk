# esp32-sdk P1.5 导入说明

本目录是从 `D:\work\sdk-esp32-poc` 分支 `codex/vocat-v0.3.13` 导出的设备侧正式工程基线，供 `D:\work\esp32-sdk` 和 GitHub `zhangff-2021/esp32-sdk` 使用。

## 导入范围

- SDK 源码：`components/livekit`、`components/sandbox_token`、`components/example_utils`
- 设备工程：`device`
- P0 结果：`docs/poc-results`
- 文档与配置：`.github`、`.gitattributes`、`.gitignore`、`AGENTS.md`、`LICENSE.txt`、`README.md`、`cspell.yml`、`lychee.toml`

## 排除范围

- `.git/`
- `build/`
- `managed_components/`
- `p0_tmp/`
- `sdkconfig`
- `dependencies.lock`
- `token_local.h`
- `*.log`
- `__pycache__`

## 额外同步

已把 `livekit1` 暂存区中工单 14/15 的设备侧改动同步到：

- `device/main/example.c`
- `device/main/p1_ready.c`
- `device/main/p1_ready.h`
- `device/test/send_agent_ready_rpc.js`
- `device/test/test_p1_logic_contract.py`
- `device/test/test_p1_session_logic.py`

已验证：

- `python -m unittest discover -s device/test -p 'test_*.py' -v`：14/14 通过
- 敏感信息扫描：`sk_ws_` / 服务器密码 / JWT 前缀均无命中
- 四个工单 14/15 设备侧文件的 SHA256 与 `livekit1` 暂存区一致

## 建议提交拆分

1. `chore: import livekit esp32 p1.5 poc baseline`
2. `feat: harden ready rpc and dispatch idempotency`

## Ready caller 绑定说明

- 生产默认策略：设备只接受静态配置/平台预先绑定的 agent caller；首个到达者不能自动获得授权。
- PoC 受限策略：`CONFIG_LK_POC_READY_CALLER_TOFU=y` 时允许首个通过 session/wake/room/dispatch/job/trace 校验的 canonical ready caller 绑定当前 session，并记录 `TOFU_BIND` 日志；该模式仅用于 PoC，不能作为工单 24/30 生产验收通过依据。

## 目标目录恢复写权限后的复制方式

在 `D:\work\esp32-sdk` 为空且可写后，把本目录全部内容复制过去，再执行：

```powershell
cd D:\work\esp32-sdk
git init
git remote add origin https://github.com/zhangff-2021/esp32-sdk.git
git add .
git commit -m "chore: import livekit esp32 p1.5 poc baseline"
git add device/main/example.c device/main/p1_ready.c device/main/p1_ready.h device/test/send_agent_ready_rpc.js
git commit -m "feat: harden ready rpc and dispatch idempotency"
```

建议在基线提交前就放置加强后的文件；如确实要拆两次，第一次先还原四个加强文件为 SDK PoC 基线，第二次再复制加强版。

