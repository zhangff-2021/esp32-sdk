# P0-5 分区与体积可行性结论

## 验证输入

- 设备工程：`H:\esp\d3-preconnect-clean`（只读输入，未修改）
- 设备分区表：`H:\esp\d3-preconnect-clean\partitions.csv`，已复制到
  `device/partitions.csv` 作为 PoC 构建输入
- 设备当前固件：`vocat_korvo_agent.bin` = `2,529,088` bytes（`0x269740`）
- PoC 工程：`device`（`esp_capture 0.7.11` 本地 override，SDK C 源码未改）
- 目标平台：ESP32-S3 / ESP-IDF 6.1 / 16MB Flash / Octal PSRAM 80MHz
- 基线构建日志：`docs/poc-results/p0e-build-device-partitions.log`
- 基线 size：`docs/poc-results/p0e-size.txt`
- 基线组件分布：`docs/poc-results/p0e-size-components.txt` / `.csv`
- 设备组件分布（由设备 map 解析）：`docs/poc-results/p0e-device-size-components.csv`
- 裁剪实验日志：`docs/poc-results/p0e-trimmed-build.log`
- 裁剪 size：`docs/poc-results/p0e-trimmed-size.txt`
- 裁剪组件分布：`docs/poc-results/p0e-trimmed-size-components.txt` / `.csv`
- 裁剪 Kconfig 片段：`docs/poc-results/p0e-trimmed-sdkconfig.fragment`

## 设备现有分区表

| 名称 | 类型/子类型 | 偏移 | 大小 | 结束 |
|---|---|---|---|---|
| nvs | data/nvs | `0x9000` | `0x5000` | `0xE000` |
| otadata | data/ota | `0xE000` | `0x2000` | `0x10000` |
| app0 | app/ota_0 | `0x10000` | `0x300000`（3MB） | `0x310000` |
| app1 | app/ota_1 | `0x310000` | `0x300000`（3MB） | `0x610000` |
| model | data/spiffs | `0x610000` | `0x1EF000`（约 1.93MB） | `0x7FF000` |
| nvs_keys | data/nvs_keys | `0x7FF000` | `0x1000` | `0x800000` |
| ui_assets | data/0x40 | `0x800000` | `0x100000`（1MB） | `0x900000` |
| （未分配） | — | `0x900000` | `0x700000`（7MB） | `0x1000000` |

结论：16MB Flash 尾部还有 7MB 未分配空间，分区重排有充足余量。

## 设备当前 app 体积

- `vocat_korvo_agent.bin`：`2,529,088` bytes（`0x269740`）
- 3MB app 分区剩余：`616,640` bytes（`0x968C0`，约 19.6%）
- 设备已有依赖/组件中与 LiveKit 相关的部分（已计入当前 app，不会重复增加）：
  - `libesp_websocket_client.a`：8,797 bytes
  - `libespressif__esp_codec_dev.a`：18,683 bytes
  - `esp-sr` 模型：`wakenet` 28,804、`nsnet3` 57,160、`nsnet` 7,823、`vadnet` 5,473、`fbs_model` 18,097 bytes
  - `libesp_audio_processor.a`：86,115 bytes
  - `libdl_lib.a`：180,025 bytes；`libespressif__esp-dl.a`：153,005 bytes
- 设备当前使用 `libesphome__micro-opus.a`（209,961 bytes）做 ACOS 链路的 Opus 编解码。

## PoC 最小工程体积与组件分布

### 基线配置（esp_capture 0.7.11 override，默认全量编解码 + 视频开启）

- `minimal.bin`：`2,661,424` bytes（`0x289C30`）
- 3MB app 分区剩余：`484,304` bytes（`0x763D0`，15%）
- Flash Code：1,950,124 bytes；Flash Data：610,160 bytes
- DIRAM：138,839 bytes（40.62%），剩余 202,921 / 341,760 bytes

主要组件（按 archive 体积）：

| Archive | Total Size | 说明 |
|---|---:|---|
| `libesp_audio_codec.a` | 875,558 | 全量音频编解码库（AAC/MP3/AMR/ALAC/LC3/Opus 等） |
| `libdl_lib.a` | 180,133 | 设备已有 |
| `libesp_stdio.a` | 170,882 | 设备已有 |
| `libespressif__esp-dl.a` | 152,861 | 设备已有 |
| `libtfpsacrypto.a` | 119,059 | 设备已有（基线 114,193） |
| `liblwip.a` | 97,503 | 设备已有 |
| `libesp_audio_processor.a` | 86,111 | 设备已有 |
| `libmbedtls.a`（合计） | 114,388 | 设备已有 36,185，DTLS/SRTP 使增量 +78,203 |
| `libpeer_default.a` | 67,454 | LiveKit/esp_peer 新增 |
| `libesp_image_effects.a` | 62,114 | gmf_video 视频链路新增 |
| `libespressif__esp_capture.a` | 36,180 | 新增 |
| `libespressif__esp_libsrtp.a` | 31,722 | 新增 |
| `libesp_audio_effects.a` | 27,846 | 新增 |
| `libespressif__gmf_core.a` | 26,140 | 新增 |
| `libespressif__gmf_video.a` | 20,934 | 新增 |
| `libespressif__esp_peer.a` | 20,495 | 新增 |
| `libespressif__gmf_audio.a` | 17,549 | 新增 |
| `liblivekit.a` | 17,309 | 新增 |
| `liblivekit__nanopb.a` | 8,747 | 新增 |
| `libtempotian__av_render.a` | 7,203 | 新增 |
| `libtempotian__media_lib_sal.a` | 4,627 | 新增 |

## 完整设备接入后的 flash 增量估算

估算方法：对 PoC 与设备的组件 archive 按名称归一化（去掉 `espressif__` / `tempotian__` 前缀）后，
只累加“PoC 有而设备没有”以及“PoC 体积大于设备”的正增量，不扣减设备独有的 LVGL、micro-opus、
设备 main 等保留代码；并剔除仅示例使用的 `codec_board` / `sandbox_token` / `example_utils`。

### 方案 A：默认配置直接接入（不可行）

- 正增量合计：1,340,563 bytes
- 剔除示例专用组件 13,440 bytes 后，LiveKit 相关增量：**1,327,123 bytes**
- 预计完整设备 app：2,529,088 + 1,327,123 = **3,856,211 bytes**
- 3MB app 分区超出：**710,483 bytes（约 22.6%）**
- 即使移除 micro-opus（209,961 bytes），仍为 3,646,250 bytes，超出约 500,522 bytes（15.9%）

结论：**默认全量配置无法放进 3MB app 分区。**

### 方案 B：裁剪配置（仅保留 Opus + 关闭视频采集）

临时在 PoC `sdkconfig` 中应用 `docs/poc-results/p0e-trimmed-sdkconfig.fragment`（实验后已恢复基线）：

- 关闭除 Opus 外的全部 `AUDIO_DECODER_*` / `AUDIO_ENCODER_*` 支持；
- 关闭 `AUDIO_SIMPLE_DEC_WAV/M4A/TS`；
- 关闭 `CONFIG_ESP_CAPTURE_ENABLE_VIDEO` 与 `CONFIG_ESP_CAPTURE_ENABLE_VIDEO_OVERLAY`。

实验结果：

- `minimal.bin`：`1,844,624` bytes（`0x1C2590`），相对基线减少 **816,800 bytes**
- 3MB app 分区剩余：`1,301,104` bytes（`0x13DA70`，41%）
- Flash Code：1,409,480 bytes；Flash Data：340,976 bytes
- DIRAM：131,859 bytes（38.58%），剩余 209,901 / 341,760 bytes
- `libesp_audio_codec.a`：875,558 → **173,545 bytes**（减少约 702KB）
- 视频链路组件基本消失：`gmf_video` / `esp_image_effects` / `esp_h264` 等不再链接；
  `esp_capture` 36,180 → 26,571 bytes
- 与设备相比的正增量（剔除示例专用组件 13,076 bytes 后）：**529,100 bytes**
- 预计完整设备 app：2,529,088 + 529,100 = **3,058,188 bytes**
- 3MB app 分区剩余：**87,540 bytes（约 2.8%）** —— 可放下但余量很紧
- 若移除设备旧 ACOS 链路的 micro-opus（209,961 bytes）：
  预计 app 约 **2,848,227 bytes**，3MB 分区剩余约 **297,501 bytes（9.5%）**

注意：以上尚未计入设备侧新增的 LiveKit 胶水代码（自定义 AFE 音源、dispatch、缓冲/状态机等），
预计再增加约 10–40KB；若保留 micro-opus，余量可能只剩约 50KB，风险偏高。

## RAM / PSRAM 基线

本工单未做实板启动，因此只有静态占用数据：

| 配置 | DIRAM 静态占用 | 占 341,760 bytes | 剩余 |
|---|---:|---:|---:|
| PoC 基线（全量编解码 + 视频） | 138,839 | 40.62% | 202,921 |
| PoC 裁剪（仅 Opus + 无视频） | 131,859 | 38.58% | 209,901 |

运行时 RAM 估算来源：

- 设备为 ESP32-S3 + 8MB PSRAM（设备 TDD 记载，`sdkconfig` 为 Octal 80MHz；16MB Flash）。
- 设备 `sdkconfig` 已开启 `CONFIG_SPIRAM_USE_MALLOC=y`、`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`，
  `SPIRAM_MALLOC_ALWAYSINTERNAL=16384`、`SPIRAM_MALLOC_RESERVE_INTERNAL=32768`；
  TLS/DTLS 大缓冲可走 PSRAM。
- 设备与 PoC 均开启 `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y`；`tempotian/media_lib_sal` 在
  该配置下用 `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM)` 创建媒体线程，
  因此 LiveKit/esp_capture/av_render 的任务栈优先分配在 PSRAM。
- LiveKit 运行时新增估算（主要走 PSRAM）：
  - `lk_peer_pub` / `lk_peer_sub`：各 25KB 栈，共 50KB
  - `aenc_0` / `Adec` / `AUD_SRC`：各 40KB 栈，共 120KB
  - `buffer_in` 6KB、`lk_eng_stream` 4KB；关闭视频后无 `venc_0`（20KB）
  - 示例 `av_render` 音频 FIFO 100KB（可调）
  - 合计约 280KB PSRAM 级分配，加上 DTLS/TLS 缓冲（mbedtls 外部内存分配）仍在 8MB PSRAM 余量内；
    实际值需实板确认。
- 内部 RAM 影响：静态 DIRAM 剩余 202,921（基线）/ 209,901（裁剪）bytes；由于媒体任务栈放 PSRAM，
  主要内部 RAM 压力来自设备已有 Wi-Fi、MQTT、LVGL/UI、esp-sr AFE 等运行时任务。
- 设备还要运行 Wi-Fi、MQTT、LVGL/UI、esp-sr AFE 等，静态余量不代表运行时可用堆；
  实板启动后及建连后的内部 RAM / PSRAM 余量需在工单 07（实板冒烟）用
  `heap_caps_get_free_size` / `heap_caps_get_largest_free_block` 实测。

## 结论

**有条件可行（3MB app 分区）。**

1. **默认配置不可行**：全量 `esp_audio_codec`（875KB）加视频链路，预计设备 app 约 3.86MB，
   超出 3MB 分区约 710KB。
2. **裁剪后可行但偏紧**：仅保留 Opus 编解码、关闭视频采集后，预计设备 app 约 3.06MB，
   3MB 分区仅剩约 87KB（2.8%）；若同时移除旧 ACOS 链路的 micro-opus（210KB），
   余量提升到约 298KB（9.5%），才算比较安全。
3. **建议在 P1 正式接入时默认采用裁剪配置**，并移除旧 ACOS Opus/WebSocket 代码；
   在实板集成构建中复核实际体积，再决定是否需要动分区表。

## 最小分区调整建议（如保留默认配置或需要更大余量）

如果必须保留全量编解码/视频，或希望 3MB 之外的确定性余量，建议把 app0/app1 扩到 4MB，
把 model / nvs_keys / ui_assets 整体后移 `0x200000`（利用尾部 7MB 未分配空间）：

```csv
# Name, Type, SubType, Offset, Size, Flags
nvs, data, nvs, 0x9000, 0x5000,
otadata, data, ota, 0xe000, 0x2000,
app0, app, ota_0, 0x10000, 0x400000,
app1, app, ota_1, 0x410000, 0x400000,
model, data, spiffs, 0x810000, 0x1EF000,
nvs_keys, data, nvs_keys, 0x9FF000, 0x1000, encrypted
ui_assets, data, 0x40, 0xA00000, 0x100000,
```

调整后：

- app0：`0x10000`–`0x410000`；app1：`0x410000`–`0x810000`（各 4MB）
- model：`0x810000`–`0x9FF000`；nvs_keys：`0x9FF000`–`0xA00000`；ui_assets：`0xA00000`–`0xB00000`
- 尾部仍剩 `0xB00000`–`0x1000000` 共 5MB 未分配
- 这是最小重排：otadata / nvs 不变；但 model、nvs_keys、ui_assets 偏移变化，
  需要同步更新烧录脚本/资源偏移引用并重新烧写这些分区，不能原地 OTA 完成。

若接受裁剪配置，则无需调整分区表，保持现有 3MB 布局即可。
