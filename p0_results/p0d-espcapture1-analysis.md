# P0-4 esp_capture 1.x 解法与 API 差异验证

## 验证输入

- 基线提交：`a91ffcb`（工单 03：esp_capture 0.7.11 本地 override）
- PoC 工程：`p0_projects/p0_minimal`
- 目标平台：ESP32-S3 / ESP-IDF 6.1
- 临时实验改动（验证后已恢复，不进入提交）：
  - `components/livekit/idf_component.yml`：`espressif/esp_capture` 从 `~0.7` 临时改为 `^1.0`
  - `p0_projects/p0_minimal/main/idf_component.yml`：移除 `esp_capture` 的 0.7 本地 override
- 依赖求解失败日志：`p0_results/p0d-espcapture1-build.log`
- 强制编译日志：`p0_results/p0d-espcapture1-forced-build.log`
- 强制实验依赖锁：`p0_results/p0d-espcapture1-forced-dependencies.lock`

## 实验一：直接升级到 esp_capture 1.x

将 SDK 的 `espressif/esp_capture` 约束从 `~0.7` 改为 `^1.0`，并移除 0.7 本地 override 后重新构建。

结果：**依赖求解阶段即失败**，未进入编译。Component Manager 报错链：

```text
livekit/livekit (0.3.13)
  -> tempotian/av_render (~0.9.1)
    -> espressif/esp_audio_effects (~1.1.0)

livekit/livekit (0.3.13)
  -> espressif/esp_capture (^1.0)
    -> espressif/gmf_audio (^1.0 / ~1.1 / ~1.2)
      -> espressif/esp_audio_effects (~1.3 / ~1.4)
```

具体原因：

- `tempotian/av_render 0.9.1` 锁定 `espressif/esp_audio_effects ~1.1.0`。
- `espressif/esp_capture 1.x` 依赖 `espressif/gmf_audio`，其各版本分别要求 `esp_audio_effects ~1.3` 或 `~1.4`。
- 两者对 `esp_audio_effects` 的版本区间无交集，版本求解失败。

结论：`esp_capture 1.x` 不是单独替换版本号就能完成的升级，至少需要同步协调 `av_render`、`gmf_audio`、`esp_audio_effects`（以及后续的 `esp_audio_codec`、`esp_video`）。

## 实验二：强制编译以定位 C 层 API 差异

为绕过上述求解冲突、观察 `esp_capture 1.x` 与 LiveKit SDK 的实际编译差异，做了一次临时强制实验（验证后已全部还原）：

1. 复制 `tempotian/av_render 0.9.1` 为本地 override，放宽其音频依赖约束：
   ```yaml
   espressif/esp_audio_codec: ">=2.5.0"
   espressif/esp_audio_effects: ">=1.3.0"
   ```
2. 保留 `esp_capture ^1.0` 并重新构建。

强制实验实际解析版本（见 `p0d-espcapture1-forced-dependencies.lock`）：

```text
espressif/esp_capture       1.2.0
espressif/gmf_audio         1.2.0
espressif/esp_audio_codec   2.7.0
espressif/esp_audio_effects 1.4.6
espressif/esp-sr            2.6.0
espressif/esp_video         1.4.1（本地 override）
espressif/esp_codec_dev     1.6.2（本地 override）
```

说明：`p0d-espcapture1-forced-build.log` 是多次重试构建的输出拼接，开头包含两条非致命的 `ESP_ROM_ELF_DIR` 环境警告（第 281、571 行），不影响后续编译错误结论。

结果：**强制构建在 `esp_capture 1.2.0` 自身编译阶段失败**，尚未编译到 LiveKit SDK 源码。

### esp_capture 1.2.0 自身编译错误

出错文件（托管组件）：

```text
p0_projects/p0_minimal/managed_components/espressif__esp_capture/impl/capture_video_src/capture_video_v4l2_src.c
```

关键错误（行号对应上述文件）：

| 行号 | 错误 |
|---|---|
| 143 | `'VIDIOC_S_DQBUF_TIMEOUT' undeclared` |
| 225 / 243 / 473 / 989 | `struct v4l2_sensor_format_enum` 为不完整类型 |
| 226 / 244 / 474 / 990 | `struct v4l2_sensor_format_enum` 无 `index` 成员 |
| 228 / 247 / 476 / 992 | `'VIDIOC_ENUM_SENSOR_FMT' undeclared` |

原因：`esp_capture 1.2.0` 依赖 `espressif/esp_video ~2.5`，其 V4L2 接口新增了 `VIDIOC_S_DQBUF_TIMEOUT`、`VIDIOC_ENUM_SENSOR_FMT` 和 `struct v4l2_sensor_format_enum`。PoC 当前本地 override 的 `esp_video` 版本为 `1.4.1`，缺少这些定义，因此 `esp_capture 1.2.0` 无法编译。

此外，依赖锁显示 `esp_capture 1.2.0` 还要求 `espressif/esp_codec_dev ~2.0.0-beta1`，而当前本地 override 的 `esp_codec_dev` 为 `1.6.2`，同样不满足其约束。这说明 `esp_codec_dev` 也在需要协调升级的清单内，而非仅“可能”。

## LiveKit SDK 对 esp_capture 的 API 使用情况

静态检查 `components/livekit` 源码，LiveKit SDK 实际使用的 `esp_capture` 接口集中在：

- `components/livekit/core/engine.c`
- `components/livekit/core/system.c`
- `components/livekit/examples/*/main/media.c`

实际调用/类型包括（核心库与示例）：

- `esp_capture_set_thread_scheduler`
- `esp_capture_sink_setup`
- `esp_capture_sink_enable`
- `esp_capture_sink_acquire_frame`
- `esp_capture_sink_release_frame`
- `esp_capture_start`
- `esp_capture_stop`
- `esp_capture_open`
- `esp_capture_new_audio_aec_src`
- `esp_capture_new_audio_dev_src`
- `esp_capture_new_video_v4l2_src`
- `esp_capture_new_video_dvp_src`
- `ESP_CAPTURE_RUN_MODE_ALWAYS`
- `ESP_CAPTURE_FMT_ID_G711A` / `ESP_CAPTURE_FMT_ID_OPUS` / `ESP_CAPTURE_FMT_ID_H264`
- `esp_capture_stream_frame_t`
- `esp_capture_thread_schedule_cfg_t`

检查 `esp_capture 1.2.0` 头文件集合（`include/esp_capture.h`、`include/esp_capture_sink.h` 等），上述已列接口与类型均仍然存在。因此从符号层面看，LiveKit SDK 对 `esp_capture` 的直接调用没有明显删除性 API gap。

但本次强制构建在 `esp_capture` 自身编译阶段就失败，**没有真正编译到 LiveKit SDK 源码**，所以不能据此断言 LiveKit SDK 在 `esp_capture 1.x` 下完全无需适配。

## 结论

1. **直接升级到 `esp_capture 1.x` 不可行**：依赖求解即失败，`av_render 0.9.1` 与 `esp_capture 1.x` 对 `esp_audio_effects` 的约束冲突。
2. **强制编译也不通过**：`esp_capture 1.2.0` 需要 `esp_video ~2.5` 的新 V4L2 接口，当前 `esp_video 1.4.1` 不满足。
3. **LiveKit SDK 的 `esp_capture` 调用面在 1.2.0 头文件中仍存在**，但需在依赖全部升级并编译通过后才能最终确认无需 C 层适配。
4. 升级 `esp_capture 1.x` 需要成套协调升级：`av_render`、`gmf_audio`、`esp_audio_codec`、`esp_audio_effects`、`esp_video`、`esp_codec_dev`，改动面和风险显著大于本地 override。

## 建议

- P0 继续采用工单 03 的 `esp_capture 0.7.11` 本地 override（仅放宽 `esp-sr` 约束）作为主路线，已编译通过且改动最小。
- 暂不将 `esp_capture 1.x` 作为 P0 升级路线；若后续必须升级，应单独开一单，整体评估 `av_render`/`gmf_*`/`esp_video` 整套依赖升级与实板回归。
