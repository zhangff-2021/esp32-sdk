# P0-3 esp_capture 本地 override 验证

## 验证输入

- 基线提交：`ce9c506`（LiveKit SDK v0.3.13）
- 冲突复现提交：`af92cd0`
- PoC 工程：`p0_projects/p0_minimal`
- 目标平台：ESP32-S3 / ESP-IDF 6.1
- 构建日志：`p0_results/p0c-override-build.log`
- 依赖锁：`p0_results/p0c-override-dependencies.lock`

## Override 内容

1. 将 `espressif__esp_capture` 0.7.11 复制到 PoC 的本地组件目录：
   `p0_projects/p0_minimal/components/espressif__esp_capture`。
2. 只修改本地 `esp_capture` 的 `idf_component.yml`：
   ```yaml
   espressif/esp-sr:
     version: ">=2.5.3"
   ```
   即放宽原先对 `esp-sr 2.1.5` 的硬约束。
3. 在 PoC `main/idf_component.yml` 中通过 `override_path` 使用该本地组件，并将 `esp-sr` 固定到设备实际锁定的 `2.6.0`。
4. LiveKit SDK C 源码未修改，正式设备工程未修改。

## 实际解析版本

```text
espressif/esp_capture    0.7.11（本地 override）
espressif/esp-sr         2.6.0
espressif/esp-dl         3.3.13
espressif/esp_codec_dev  1.6.2（本地 override）
```

## 构建结果

**构建成功。**

- 构建日志末尾包含 `Project build complete`。
- 固件大小：`0x289c30` bytes（`2,661,424` bytes，约 `2.54 MiB`）。
- 相对基线 `0x24fdb0`（`2,424,240` bytes）增加 `0x39e80` bytes（`237,184` bytes）。
- 3 MB app 分区剩余：`0x763d0` bytes（`484,304` bytes，约 15%）。

## SDK C 源码适配结论

**当前构建不需要修改 LiveKit SDK C 源码。**

`esp_capture 0.7.11` 中实际使用 `esp-sr` 的源码（AFE、VADN、模型初始化等）在 `esp-sr 2.6.0` 下可以编译并链接。仍存在以下非阻断警告：

- `esp_gmf_core` 使用已弃用的 `pxTaskGetStackStart`。
- `tempotian/codec_board` 使用已标记 EOL 的 legacy I2C 驱动。
- 构建环境未设置 `ESP_ROM_ELF_DIR`，生成 gdbinit 时出现警告，但不影响固件生成。

## 风险与下一步

- 编译通过只证明 API/头文件层面兼容，不能替代实板验证。
- 需要在后续实板冒烟中确认 AFE/VAD 初始化、音频采集和运行时行为。
- 该 override 方案可以作为 P0 主路线；如果运行时出现兼容性问题，再执行工单 04 评估 `esp_capture 1.x`。
