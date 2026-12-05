# Osmium for Linux

Linux x86_64 (`amd64`) 和 ARM64 (`aarch64`) 共用仓库的 Flutter 桌面工程和连接协议。可用设备码和验证码连接其他 Osmium 设备。Ubuntu 26.04 的 GNOME Wayland 会话和 X11 会话均可开启「允许远程控制」。应用使用已有的加密传输，支持直连及中继。

Wayland 受控端通过桌面门户授权，使用 PipeWire 采集屏幕并通过 libei 提交键鼠事件。X11 受控端通过 X11 接口进行采集和控制。两种会话均支持仅观看和显示器切换。视频使用 FFmpeg 软件编解码，支持 SDR H.264 和 HEVC，主控还可在 FFmpeg 提供对应解码器时播放 AV1。视频配置上限为直连 3840×2160 / 60 FPS、中继 1920×1080 / 60 FPS，实际帧率取决于设备算力。音频使用 PulseAudio 接口，兼容 PipeWire 的 PulseAudio 服务。Linux 版支持纯文本剪贴板和手动文件传输。游戏手柄、隐私屏、虚拟显示器和登录前受控属于当前 Linux 版的未实现功能。

## 从源码构建

在 Ubuntu 24.04 或 26.04 的 x86_64 或 ARM64 系统上安装以下依赖。Flutter 使用仓库固定的 3.47.9 版本。ARM64 可从 Flutter 的 Git 标签安装 SDK，再运行 `flutter precache --linux`。

```sh
sudo apt-get update
sudo apt-get install clang cmake ninja-build pkg-config libgtk-3-dev libsecret-1-dev libjsoncpp-dev \
  libavcodec-dev libavutil-dev libswscale-dev libpulse-dev \
  libx11-xcb-dev libxrandr-dev libxfixes-dev libxtst-dev

git submodule update --init --recursive
cd mac
flutter pub get --enforce-lockfile
flutter build linux --release --no-pub
```

构建目录为 `mac/build/linux/x64/release/bundle` 或 `mac/build/linux/arm64/release/bundle`。GitHub Actions 的 **Build Linux** 在两种架构上分别运行构建，并输出相应的压缩包和 SHA-256 校验文件。

在 Ubuntu 26.04 构建 Wayland 受控功能时，另安装 `libpipewire-0.3-dev libei-dev`。CMake 检测到这些库后会启用 Wayland 后端。

## Ubuntu 26.04 安装包

在同架构的 Ubuntu 26.04 环境中使用上面的步骤构建 Release，然后运行下面的打包脚本。脚本需要 `dpkg-dev` 和 `binutils`，会根据该环境的运行库生成安装依赖。

```sh
# 在 mac/ 目录运行。ARM64 使用 build/linux/arm64/release/bundle。
bash linux/package-deb.sh build/linux/x64/release/bundle build/deliverables/ubuntu-26.04
```

选择本机架构对应的 `amd64.deb` 或 `arm64.deb`，例如 `sudo apt install ./osmium-remote_1.3.0+10-5_amd64.deb`。安装后从应用菜单打开 Osmium，也可以运行 `osmium-remote`。

### 允许 Wayland 受控

在已登录的 GNOME Wayland 会话中点击「允许远程控制」。在系统弹窗里选择要共享的显示器，并在需要操控时授权键盘和鼠标。看到设备码与验证码后，可从另一台设备发起连接。关闭「允许远程控制」会结束当前屏幕共享。后续开启时由桌面门户决定能否恢复授权。 [Ubuntu 26.04 发布说明](https://documentation.ubuntu.com/release-notes/26.04/summary-for-lts-users/)

Windows 主控可在「端口映射」页为当前设备添加 TCP 转发。目标地址由被控端访问，启用时被控端会显示目标地址和端口供本机用户确认。关闭规则或结束远控会话会关闭转发。同一页可将文件或文件夹通过 P2P 直连上传，接收文件保存在文档目录下的 `OsmiumReceived`。

## 运行

在 Ubuntu 24.04 上运行已解包的客户端需要 GTK 3、FFmpeg 和以下运行库。桌面会话还需提供 Secret Service 以保存登录信息，例如 GNOME Keyring。文件选择器使用 `zenity` 或 `kdialog`。

```sh
sudo apt-get install libgtk-3-0t64 libsecret-1-0 libjsoncpp25 libavcodec60 libavutil58 libswscale7 \
  libpulse0 libx11-xcb1 libxrandr2 libxfixes3 libxtst6 zenity
./osmium
```

请保留应用目录中的 `data/` 和 `lib/`。ARM64 桌面使用 Skia 渲染，兼容软件 OpenGL。人机验证会在系统浏览器中打开。

## 验证

```sh
cd mac
flutter test --no-pub
cmake -S linux/engine -B build/linux-session-test -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux-session-test --target osmium_linux_session_test
XDG_SESSION_TYPE=x11 xvfb-run -a -s '-screen 0 800x600x24' \
  build/linux-session-test/osmium_linux_session_test
```

回归测试在隔离的 X11 显示中完成加密握手、屏幕捕获、视频编解码、键鼠控制和仅观看权限验证。运行测试需安装 `xvfb` 和 `xauth`。
