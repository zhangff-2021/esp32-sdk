# P0 结论文档与下一步决策

## 结论

**P0 有条件通过。**

P0 已完成最小工程编译、设备依赖冲突复现、本地 override 方案验证、`esp_capture 1.x` 可行性排除、
3MB app 分区与体积评估。结论是：技术路线可行，但必须按本文件约束执行，并先完成实板冒烟验证，
才能进入 P1 正式设备接入。

## P0 范围与边界

- PoC 仓库：`D:\work\sdk-esp32-poc`，分支 `codex/vocat-v0.3.13`
- PoC 工程：`device`
- 目标平台：ESP32-S3 / ESP-IDF 6.1
- 正式设备工程：`H:\esp\d3-preconnect-clean` 未修改
- 114 平台容器未修改
- 未接 MQTT、Token 握手、dispatch metadata、agent_ready 门控、UI 改造
- 未写 P1/P2 实现代码

## 推荐依赖方案

**采用工单 03 的 `esp_capture 0.7.11` 本地 override，不升级到 `esp_capture 1.x`。**

- LiveKit SDK v0.3.13 依赖 `esp_capture ~0.7`，而 `esp_capture 0.7.x` 的 manifest 锁定 `esp-sr 2.1.5`，
  与设备 `esp-sr 2.6.0` 冲突（工单 02）。
- 本地 override 只放宽 `esp_capture` 的 `esp-sr` 约束为 `>=2.5.3`，不改 LiveKit SDK C 源码，
  在 `esp-sr 2.6.0` / `esp-dl 3.3.13` / `esp_codec_dev 1.6.2` 下编译成功（工单 03）。
- `esp_capture 1.x` 直接升级在依赖求解阶段失败（`av_render 0.9.1` 锁 `esp_audio_effects ~1.1.0`，
  与 `esp_capture 1.x -> gmf_audio` 要求的 `~1.3/~1.4` 冲突）；强制编译也因 `esp_video 1.4.1`
  缺少新 V4L2 接口而在 `esp_capture 1.2.0` 自身失败，且 `esp_codec_dev 1.6.2` 不满足其
  `~2.0.0-beta1` 约束（工单 04）。
- 不采用回退设备 `esp-sr` 到 2.1.5 的方案，避免破坏现有 WakeNet/AFE/模型能力。

## 分区与体积结论

**3MB app 分区有条件可行，无需强制重排分区；默认全量配置不可行。**

- 设备当前 app：`2,529,088` bytes（`0x269740`），3MB 分区剩余 616,640 bytes（19.6%）。
- PoC 全量基线：`2,661,424` bytes；估算接入设备后 app 约 **3.86MB**，
  超出 3MB 约 710KB，**不可行**。
- 裁剪配置（仅保留 Opus 编解码、关闭视频采集）：
  - PoC 降至 `1,844,624` bytes，减少 816,800 bytes；
  - 预计设备 app 约 **3.06MB**，3MB 分区仅余约 87KB（2.8%），偏紧；
  - 若同时移除旧 ACOS 链路的 micro-opus（209,961 bytes），预计 app 约 **2.85MB**，
    余量约 298KB（9.5%），较安全。
- 因此 P1 正式接入必须：
  1. 采用裁剪配置（`docs/poc-results/p0e-trimmed-sdkconfig.fragment`：Opus-only + 关闭视频）；
  2. 建议移除旧 ACOS 链路的 micro-opus/Opus 编解码代码，为 LiveKit 胶水代码和后续迭代留出余量；
  3. 在实板集成构建中复核实际体积；若必须保留全量配置或需要更大余量，再将 app0/app1 扩到 4MB
     并把 `model`/`nvs_keys`/`ui_assets` 后移 `0x200000`（最小分区重排方案见工单 05 分析文档）。

## RAM / PSRAM 结论

- 本阶段未做实板启动，仅有静态数据：
  - PoC 基线 DIRAM：138,839 / 341,760 bytes（40.62%），剩余 202,921 bytes；
  - PoC 裁剪 DIRAM：131,859 / 341,760 bytes（38.58%），剩余 209,901 bytes。
- 设备为 16MB Flash + 8MB PSRAM（Octal 80MHz），已开启 `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`、
  `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y`；LiveKit/esp_capture/av_render 媒体线程栈
  由 `media_lib_sal` 分配到 PSRAM，估算约 280KB PSRAM 级分配（含示例 100KB 音频 FIFO）。
- 运行时内部 RAM / PSRAM 余量**尚未实测**，必须在工单 07 实板冒烟中记录，作为进入 P1 的前置条件。

## 是否进入 P1

**有条件进入 P1：先完成工单 07 实板冒烟，通过后再进入 P1。**

### 进入 P1 的前置条件

1. 完成工单 07（实板冒烟，进入 P1 的必经前置条件；若决定不进入 P1 则可跳过）：
   仅使用静态预生成 JWT 连接测试 LiveKit 房间，
   日志出现 `Room state: Connected`；不接 MQTT / Token 握手 / dispatch / agent_ready。
2. 打开 `CONFIG_LK_BENCHMARK=y`，记录 signaling / peer 建连耗时，作为后续“唤醒即建连”
   时延预算的实板基线。
3. 记录启动后及建连后的内部 RAM / PSRAM 空闲（`heap_caps_get_free_size` /
   `heap_caps_get_largest_free_block`），确认运行时内存满足要求。
4. P1 实现默认采用裁剪配置（Opus-only + 关闭视频），并移除旧 ACOS 的 micro-opus/WebSocket 编解码链路；
   若实板集成后 3MB 分区余量不足，再执行 4MB 分区重排方案。

### P1 待验证/待解决的风险

- 自定义 AFE 音源接入 `esp_capture`：保留设备现有 esp-sr AFE/AEC/WakeNet，
  不使用 esp_capture 内置 AEC 源，避免双重 AEC。
- 静音帧输出、唤醒后建连时序、agent ready 门控与“首句不丢”的端到端验证。
- 实板 3MB 分区余量（含 LiveKit 胶水代码）与运行时内部 RAM 余量。
- `esp_capture 0.7.11` 与 `esp-sr 2.6.0` 仅编译验证通过，运行时 AFE/VAD/音频采集行为仍需实板确认。

## P0 证据文件汇总

### 工单 01：最小工程基线

- 提交：`ce9c506`
- 工程：`D:\work\sdk-esp32-poc\p0_projects\p0_minimal`
- 构建日志：`docs/poc-results/p0a-build.log`
- size：`docs/poc-results/p0a-size.txt`（`2,424,240` bytes / `0x24fdb0`）
- 依赖锁：`docs/poc-results/p0a-dependencies.lock`
- sdkconfig diff：`docs/poc-results/p0a-sdkconfig.diff`
- 其他：`p0a-set-target.log`、`p0a-reconfigure.log`、`p0a-idf-tools-install.log`、`p0a-activate-export.log`、`p0a-fullclean.log`

### 工单 02：依赖冲突复现

- 提交：`af92cd0`
- 分析：`docs/poc-results/p0b-dependency-analysis.md`
- 日志：`docs/poc-results/p0b-conflict.log`

### 工单 03：`esp_capture 0.7.11` 本地 override

- 提交：`a91ffcb`
- 分析：`docs/poc-results/p0c-override-analysis.md`
- 构建日志：`docs/poc-results/p0c-override-build.log`
- 依赖锁：`docs/poc-results/p0c-override-dependencies.lock`
- 结果：编译成功，固件 `2,661,424` bytes（`0x289c30`），3MB 分区余 15%

### 工单 04：`esp_capture 1.x` 排除

- 提交：`8603334`；审查修正：`2e52bf9`
- 分析：`docs/poc-results/p0d-espcapture1-analysis.md`
- 日志：`docs/poc-results/p0d-espcapture1-build.log`、`docs/poc-results/p0d-espcapture1-forced-build.log`
- 依赖锁：`docs/poc-results/p0d-espcapture1-forced-dependencies.lock`

### 工单 05：分区与体积

- 提交：`e3d9ba0`；审查修正：`1f29cba`
- 分析：`docs/poc-results/p0e-partition-analysis.md`
- 设备分区表输入：`device/partitions.csv`（与设备 `partitions.csv` 一致）
- 基线 size / 组件：`docs/poc-results/p0e-size.txt`、`p0e-size-components.txt`、`p0e-size-components.csv`
- 设备组件：`docs/poc-results/p0e-device-size-components.csv`
- 裁剪实验：`docs/poc-results/p0e-trimmed-build.log`、`p0e-trimmed-size.txt`、
  `p0e-trimmed-size-components.txt`、`p0e-trimmed-size-components.csv`、
  `p0e-trimmed-sdkconfig.fragment`
- 设备分区表验证构建日志：`docs/poc-results/p0e-build-device-partitions.log`

### 工单 06：本文件

- `docs/poc-results/P0-CONCLUSION.md`

## 下一步

1. 执行工单 07：实板冒烟（静态 JWT、`Room state: Connected`、`CONFIG_LK_BENCHMARK` 耗时、RAM/PSRAM）。
2. 工单 07 通过后，进入 P1：设备侧 LiveKit 音频接入（自定义 AFE 音源、裁剪配置、移除旧 ACOS Opus 链路）。
3. 不在 P0 阶段改动正式设备工程或 114 平台。
