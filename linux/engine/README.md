# Osmium Linux 被控端引擎（linux-host 分支）

> 目标：让现有 Osmium 客户端（Android / Web / Windows / macOS）直连 Linux 被控端。
> 结构照 `mac/macos/engine/` 先例：独立引擎树 + 复用 `native/osmium-engine/include/`
> （协议/传输件）与 `mobile/android/app/src/main/cpp/`（MobileTransport/MobileCrypto）。
> 移植地图：`/home/luis/build/osmium-linux-porting-map.md`。

## 模块

| 文件 | 职责 | 状态 |
|---|---|---|
| `LinuxHost.h/.cpp` | 会话编排（对照 `AppleHost.mm`）：auth→采集线程→VideoChunk 分块加密发送→收包注入 | 进行中 |
| `LinuxCapture.h/.cpp` | Mutter ScreenCast 直抓 → PipeWire → BGRA 帧（对照 `HostCapture.cpp`） | 进行中 |
| `LinuxEncoder.h/.cpp` | FFmpeg NVENC（回落 libx264）（对照 `HostVideoEncoder.cpp`） | 进行中 |
| `LinuxInput.h/.cpp` | uinput 注入：VK/scancode→evdev、鼠标/滚轮/触摸（对照 `HostInputInjector.cpp`） | 进行中 |

## 构建

```bash
sudo apt install cmake libpipewire-0.3-dev libpulse-dev libavcodec-dev libavutil-dev \
                 libswresample-dev libopus-dev libmbedtls-dev
cmake -S linux/engine -B linux/engine/build -DCMAKE_BUILD_TYPE=Release
cmake --build linux/engine/build -j
```

产出：`libosmium_linux_engine.so` + `osmium_host_protocol_test`（协议回归，复用 mac 的测试基线）。

## 平台差异备忘（PR 说明素材）

- 抓屏：GNOME 下走 `org.gnome.Mutter.ScreenCast`（免 portal 弹窗的自授权直抓），
  无人值守授权语义与 Windows 服务/安全桌面不同——见移植地图 §3.1/§7。
- 输入：`/dev/uinput` 设备级注入；`InputUnicodeText` 无 evdev 对应（MVP 用键位映射，
  二期 `zwp_virtual_keyboard_v1`）。
- 虚拟显示/虚拟 HID 驱动：Linux 不需要（Mutter 虚拟输出 + uinput 手柄），
  对应导出打桩返回"不支持"。
