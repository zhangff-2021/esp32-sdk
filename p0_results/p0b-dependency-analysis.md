# P0-2 依赖冲突分析

## 验证输入

- 基线提交：`ce9c506`（LiveKit SDK v0.3.13）
- PoC 工程：`p0_projects/p0_minimal`
- 目标平台：ESP32-S3 / ESP-IDF 6.1
- 设备侧约束：
  - `idf >=6.1.0,<6.2.0`
  - `espressif/esp-sr >=2.5.3`（正式设备锁到 `2.6.0`）
  - `espressif/esp-dl 3.3.13`
  - `espressif/esp_codec_dev ^1.6.2`
- 复现命令：`idf.py reconfigure`
- 完整日志：`p0_results/p0b-conflict.log`

## 结论

**已确认冲突：LiveKit SDK v0.3.13 与设备侧 `esp-sr 2.6.0` 不能直接通过 Component Manager 共存。**

Component Manager 的求解链如下：

```text
livekit/livekit (0.3.13)
  -> espressif/esp_capture (~0.7)
    -> espressif/esp_capture (0.7.11)
      -> espressif/esp-sr (2.1.5)
```

同时项目直接约束：

```text
espressif/esp-sr (>=2.5.3)
```

`esp_capture` 0.7.x 的约束是硬约束：0.7.1 至 0.7.11 都要求 `esp-sr 2.1.5`，0.7.0 要求 `1.9.5`；没有任何 0.7.x 版本接受 `>=2.5.3`。因此求解器报 `Version solving failed`。

本次失败发生在 `esp-sr` 约束求解阶段，尚未进入 `esp-dl` 的最终兼容性判断。`esp_codec_dev` 当前由本地 override 提供 `1.6.2`，不是本次冲突的阻断点。

## 后续可验证解法

1. **本地 override `esp_capture 0.7.11`（优先）**
   - 放宽 `esp_capture` manifest 中 `esp-sr == 2.1.5` 的约束，改为接受 `>=2.5.3`。
   - 保持 LiveKit SDK C 源码不变，验证是否能编译。
   - 风险：`esp_capture` 0.7.x 可能使用了 `esp-sr 2.1.5` 与 `2.6.0` 之间不兼容的 API。

2. **升级 `esp_capture` 到 1.x**
   - 修改 LiveKit SDK 对 `esp_capture ~0.7` 的依赖到 1.x。
   - 验证 1.x 是否支持 `esp-sr 2.6.0`，并记录 SDK C 层 API 差异与适配量。
   - 风险：`esp_capture` 1.x 可能改变 `esp_capture_audio_src_if_t`、编码器或媒体管线接口。

3. **回退设备侧 `esp-sr` 到 2.1.5**
   - 理论上可满足当前 SDK，但会改变设备现有 WakeNet/AFE/模型能力，不建议作为 PoC 主路线。

4. **在设备工程中隔离音频采集链路**
   - 由设备现有 `esp-sr 2.6.0` 处理唤醒/AFE，再通过自定义音频源适配给 `esp_capture`。
   - 仍无法绕开 Component Manager 的 manifest 版本冲突，必须先解决依赖声明，因此不能单独作为当前解法。

## 建议

先执行工单 03：本地 override `esp_capture 0.7.11`，只放宽 manifest 约束并编译验证。若 API 编译失败或运行时风险不可接受，再执行工单 04：升级 `esp_capture` 1.x 并评估 SDK C 层适配量。
