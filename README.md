# 本地 RTMP 服务 · obs-local-rtmp

OBS for Android 插件：把 Android 设备变成一个**内置 RTMP 服务端**。OBS 可以把直播推送到本机
`localhost`，VLC 等设备再从本机或局域网拉流观看。

本插件只负责提供 RTMP 服务端和复制地址，不修改 OBS 的推流设置。

## 功能

- 内置 RTMP 服务端，默认端口 `1935`，可在停靠面板中改成其他端口。
- OBS 推流地址：`rtmp://127.0.0.1:<端口>/live`，串流密钥：`stream`。
- 完整 RTMP 链接：`rtmp://127.0.0.1:<端口>/live/stream`。
- 可一键复制 OBS 推流地址、完整 RTMP 链接、VLC 本机/局域网观看地址。
- 可切换“仅本机监听（127.0.0.1）”，关闭后局域网内设备可用本机局域网 IP 拉流。
- 使用 GOP 缓存，让新连接的 VLC 等播放器更快出画面。
- 自动检测局域网 IPv4，端口、监听模式和自动启动设置会保存。

## 安装

1. 下载 Release 中的 `local-rtmp-1.0.1-arm64.obsplugin`。
2. 在 OBS for Android 中打开 **☰ → 工具 → 插件管理器 → 导入插件**。
3. 选择 `.obsplugin` 文件，确认安装并重启 OBS。
4. 在“停靠窗口”里启用“本地 RTMP 服务”面板。

需要 OBS for Android **0.5.1 / arm64-v8a**（宿主 Qt 6.12.x）。

## 使用

1. 打开“本地 RTMP 服务”停靠面板，确认状态为“运行中”。
2. 在 OBS 的“设置 → 直播”中填写：
   - 服务器：`rtmp://127.0.0.1:1935/live`
   - 串流密钥：`stream`
3. 开始推流后，VLC 打开完整 RTMP 链接：
   - 本机：`rtmp://127.0.0.1:1935/live/stream`
   - 局域网：面板中“局域网观看地址”显示的地址，例如 `rtmp://192.168.1.50:1935/live/stream`
4. 需要换端口时，修改端口并点“应用端口”；如果服务正在运行，会自动重启。

> RTMP 没有鉴权，也没有加密。请不要把端口映射到公网，只在可信的 Wi-Fi/热点中使用。

## 构建

插件遵循 OBS for Android Plugin SDK：

- 架构：`arm64-v8a`
- 层级：`qt-ui`（Qt 6.12.x）
- ABI：v1，NDK r30，minSdk 29
- 原生依赖：`rtmp-cpp`（MIT）以静态方式编入插件，不额外携带 `.so`

GitHub Actions 工作流会下载官方 SDK、Qt 6.12.1 与 NDK r30，编译后运行
`pack-obsplugin.py` 和插件目录的 `verify_plugin.py --package` 静态验包。

```bash
cmake -S . -B build-arm64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-29 \
  -DANDROID_STL=c++_shared \
  -DQT_HOST_PATH="$QT_HOST_PATH" \
  -DCMAKE_FIND_ROOT_PATH="$QT_ANDROID_PREFIX;$OBS_SDK_DIR" \
  -DCMAKE_PREFIX_PATH="$QT_ANDROID_PREFIX;$OBS_SDK_DIR"
cmake --build build-arm64
```

## 许可

- 插件自身：GPL-2.0-or-later
- `third_party/rtmp-cpp`：MIT License，Copyright (c) 2025 Exil Productions

`rtmp-cpp` 的许可文本随插件数据目录一起分发。
