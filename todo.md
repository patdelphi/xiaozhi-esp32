# 升级至官方 xiaozhi-esp32 v2.6.0 并精简应用计划（todo.md）

## 1. 目标与变更范围

- **基线升级**：从当前 `v2.2.2`（`backup/v2.2.2-before-upgrade` @ `6d1d3d9`）升级到官方 `78/xiaozhi-esp32` **`v2.6.0`**（`4de00ae`，`ESP-IDF v6.0.1`）。
- **删除模块**：移除音乐播放（`music_ui.cc`、`SetMusic*`、核心音乐播放补丁）与番茄时钟/白噪音（`pomodoro_ui.cc`、`pomodoro_manager.*`、`sdcard_manager.*`、`self.pomodoro.*` 工具）。
- **语音唤醒**：按 `v2.6.0` 官方 ESP32-S3 默认配置启用 **“你好小智”**（`CONFIG_USE_AFE_WAKE_WORD=y` + `CONFIG_SR_WN_WN9_NIHAOXIAOZHI_TTS=y`）。
- **保留能力**：
  - 首页（`MODE_WEATHER`）：四宫格时钟/日历/天气/SHTC3 温湿度/AI 对话与表情/NVS 备忘录首页。
  - 无线投屏（`MODE_CAST`）：板载 `CastManager`（HTTP `:8080`）、`cast_ui.cc` 等待页、`RLCD_DisplayMono1Bit` 1-bit 直写刷新、语音通话保护，以及 `tools/cast_server/` 与 `flash_package/`、`docs/`、`make.bat`/`make.ps1`。
  - 两页切换：`KEY` 按键（GPIO18）单击与语音 `self.disp.switch`（`toggle`/`weather`/`cast`）在首页与无线投屏页间切换。

## 2. 实施阶段

1. **阶段 1：备份与编译环境准备**
2. **阶段 2：切换官方 `v2.6.0` 代码底座**
3. **阶段 3：移植两页 UI 与无线投屏至 `main/boards/waveshare/esp32-s3-rlcd-4.2/` 并启用唤醒词**
4. **阶段 4：全量编译、打包、串口烧录、推屏验证与提交推送**

## 3. 完成标准

- [x] `backup/v2.2.2-before-upgrade` 已创建，`ESP-IDF v6.0.1` `idf.py` 可正常执行。
- [x] 核心代码对齐官方 `v2.6.0`，音乐与番茄钟完全移除，唤醒词“你好小智”（`wn9_nihaoxiaozhi_tts`）已启用。
- [x] `make.bat build full` 零错误编出 `v2.6.0` 固件并更新 `flash_package/`，App 与资源分区余量充足（App 剩余 `33.51%`，Assets 剩余 `85.52%`）。
- [x] `tools/cast_server/tests/test_cast_server.py` `22/22` 通过，`flash_package\flash.bat -CheckOnly` 通过。
- [x] 固件已烧录至 `COM5`，Wi-Fi 联网、NTP 同步、中文字库、`srmodels` 唤醒模型与 `CastServer` 推帧全部实测通过。

---

# 阶段 6：新增第三个界面 — Las Vegas 老虎机（`MODE_SLOT`）

## 1. 目标与变更范围

- **三页结构**：在 `CustomLcdDisplay` 中新增第 3 个页面 `MODE_SLOT`（首页 `MODE_WEATHER` ↔ 无线投屏 `MODE_CAST` ↔ Las Vegas 老虎机 `MODE_SLOT` 循环切换，同时支持语音 `self.disp.switch` 切换）。
- **Las Vegas 双机台**：
  - **Classic 777**：3 轴 × 3 可见行（中心单赔付线 + 右侧拟真机械拉杆动效），加权 32-stop 虚拟滚轮表。
  - **Vegas 5 线复杂 Slot**：5 轴 × 3 行 + 5 条拉斯维加斯标准赔付线（中/上/下/V/倒V），含 `WILD` 百搭与 `FREE` Scatter（触发 Free Spins 与 2× 倍率）。
- **核心玩法与持久经济**：初始资金 `1000`，可玩至 `0`（自动压注缩容防卡死）或持续增值，归零触发破产提示弹窗一键新开一局；支持 `BOOT` 双击/菜单开启自动拉杆（Auto-Spin），NVS 持久化资金/机台/档位/静音开关/最高余额。
- **硬件适配与安全约束**：
  - 严格禁止对 `BOOT`（GPIO0）注册 `OnLongPress`（硬件长按即断电关机）。
  - 顶部常驻黑白高对比操作说明栏，明确显示 `BOOT`（单/双击）与 `KEY`（单/双/长按）功能。
  - 24 kHz 复古街机 PCM 合成音效通过 `AudioService::TryPushPcmToPlaybackQueue` 非阻塞输出（仅在 `kDeviceStateIdle` 且开启音效时发声，不抢占 I2S 或破坏唤醒词）。

## 2. 实施阶段

1. **步骤 1**：更新 `todo.md` 并在 `AudioService` 中新增 `TryPushPcmToPlaybackQueue` 非阻塞 PCM 音效队列接口。
2. **步骤 2**：实现纯 C++ 核心引擎 `slot_engine.{h,cc}`，完成主机端单元测试与 10 万次蒙特卡洛 RTP 验证（目标 93%–99%）。
3. **步骤 3**：生成 12×12 中文 1-bit 点阵字库 `slot_font_cn.h` 与 400×300 直绘渲染器 `slot_renderer.{h,cc}`（顶部说明栏、HUD、双机台舞台、拉杆/滚动/听牌/金币动画、菜单与赔率表）。
4. **步骤 4**：创建 `slot_manager.{h,cc}`（NVS、PSRAM 帧缓冲、FreeRTOS 任务、复古合成音效）并集成到 `CustomLcdDisplay`、`DataUpdateTask`、`waveshare-s3-rlcd-4.2.cc` 与 `self.disp.switch`。
5. **步骤 5**：通过测试、全量编译打包、烧录 `COM5` 验证及提交推送 `origin/main`。

## 3. 完成标准

- [x] 主机端 `test_slot_engine` 所有单元测试与双机台 10 万次 RTP 校验（93%–99%）通过，`RLCD 400x300` 位打包与 LUT 15,000 字节比特级一致；`test_cast_server.py` `22/22` 通过。
- [x] `BOOT` 按钮未注册任何 `OnLongPress`，且各界面顶部提示栏准确清晰。
- [x] `make.bat build full` 在 ESP-IDF `v6.0.1` 下零错误构建（优化后 `xiaozhi.bin` 占 `2,776,976 B`，`ota_0` 剩余 `33%`），`flash_package\flash.bat -CheckOnly` 通过。
- [x] `COM5` 烧录启动日志确认 `App 2.6.0`、`ESP-IDF v6.0.1`、`srmodels`（`wn9_nihaoxiaozhi_tts`）、Wi-Fi 自动重连、NTP 对时、`SlotManager` 按需就绪与 `CastServer` 推屏正常。
- [x] 系统效率与资源优化全部完成（NVS 单 blob 12s 节流写盘、零拷贝单向量音效缓冲、空闲 `portMAX_DELAY` 零唤醒与按需初始化、`400x300` 免 LUT 高速位打包、字库裁剪到 314 字、扫描线三角形/圆形光栅化）并提交推送到 `origin/main`。
