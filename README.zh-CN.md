# libavplaycore

[English](README.md) | **简体中文**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

 C++ 音视频FFMPEG播放器内核的动态库封装。内核仅依赖C++11和FFMPEG，把**解码后的帧**通过回调交给上层渲染。

<p align="center">
  <img src="docs/screenshot.jpg" width="820"
       alt="示例程序 QAVPlayer 窗口：上方为视频画面，下方为进度条、播放控制与音频频谱">
</p>

*示例程序 `QAVPlayer` 运行效果：进度条、播放控制、实时音频频谱与全屏切换。*

## 特性

- **三段式流水线**：读包 / 解码 / 输出各自独立线程，队列解耦，互不阻塞
- **D3D11VA 硬件解码**，DXVA2 兜底；支持 HEVC 10bit（P010）
- **音频主时钟同步**：有音频时以音频时钟为准，视频按 pts 对齐并做丢帧/等待；纯视频文件自动切到视频自走时钟
- **seek / 倍速 / 音量 / 暂停**，seek 用 `serial`（流水代号）丢弃旧帧，播放中跳转不会闪出上一位置的画面
- **帧描述封闭化**：不向外部暴露 `AVPixelFormat`，而是拆成 layout / chroma / bitDepth / 颜色元数据几个正交维度，渲染端不需要认识两百多种像素格式
- 内核不依赖 Qt；对外只有值语义的帧句柄 + 观察者回调 + 一条 UTF-8 日志回调

## 架构

三个观察者由上层实现，内核只在合适的时机回调：

| 观察者 | 回调 | 说明 |
|---|---|---|
| `ObserverVideo` | `paintVedio(QVideoFrame)` | 解码线程调用，帧以值语义移交，上层拿到后即拥有 |
| `ObserverAudio` | `paintAudio(QAudioFrame)` | 同上，音频帧已重采样为设备格式 |
| `ObserverPlay` | `notifyState` / `notifyFinished` / `notifySeekDone` / `notifyDuration` / `notifyError` | 播放状态、时长、seek 完成、错误（UTF-8） |





## 用Qt构建内核

把ffmpeg的依赖文件放到 `3rdparty/ffmpeg/`,

用Qt5的QtCreator打开libavplaycore.pro项目文件，

产物统一输出到 `3rdparty/ffmpeg/bin/`：

- `avplaycore.dll` / `avplaycored.dll`（内核）
- `QAVPlayer.exe`（示例）

### 用 CMake 构建内核（可选，跨平台）

仅构建avplaycore内核，是纯 C++11。

| 平台 | 架构 | 工具链 | 产物 |
|---|---|---|---|
| Windows | x86 / x64 | MSVC 2015+ | `avplaycore.dll` + `avplaycore.lib` |
| Windows | x86 / x64 | MinGW-w64 / clang | `avplaycore.dll` + `libavplaycore.dll.a` |
| Linux | x86 / x64 / arm64 | GCC / Clang | `libavplaycore.so.1.0.0`（含 `.so.1`、`.so` 软链） |
| macOS | x64 / arm64 | Clang | `libavplaycore.1.0.0.dylib` |

FFmpeg 版本与平台由你自己决定：给每个目标平台/架构准备一份对应的 SDK，用
`AVPLAYCORE_FFMPEG_ROOT` 指过去即可，CMake 会自动在 `<SDK>/lib`、`lib64`、`bin` 下
按 `lib<name>.dll.a` → `<name>.lib` → `lib<name>.so*` → `lib<name>.a` 的顺序找库。

```bash
# Windows / MSVC x64
cmake -S . -B build-cmake/win-msvc64 -G "Visual Studio 17 2022" -A x64 \
      -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-msvc-x64
cmake --build build-cmake/win-msvc64 --config Release

# Windows / MinGW x64（32 位换成 mingw730_32 + 32 位 SDK）
cmake -S . -B build-cmake/win-mingw64 -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release \
      -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-mingw64
cmake --build build-cmake/win-mingw64 -j8

# Linux x64（FFmpeg 走发行版包时 ROOT 指向 /usr）
cmake -S . -B build-cmake/linux64 -DCMAKE_BUILD_TYPE=Release \
      -DAVPLAYCORE_FFMPEG_ROOT=/usr/local
cmake --build build-cmake/linux64 -j8
```

常用变量：

| 变量 | 默认值 | 说明 |
|---|---|---|
| `AVPLAYCORE_FFMPEG_ROOT` | `3rdparty/ffmpeg` | FFmpeg SDK 根（含 `include/`、`lib/`，Windows 还需 `bin/`） |
| `AVPLAYCORE_FFMPEG_LIBDIR` | 自动探测 | 库所在目录，SDK 布局不标准时指定 |
| `AVPLAYCORE_COMPONENTS` | `avdevice;avfilter;avformat;avcodec;swresample;avutil` | 精简 FFmpeg 构建缺某个库时裁剪 |
| `AVPLAYCORE_MINIAUDIO_DIR` | `3rdparty/miniaudio` | `miniaudio.h` / `miniaudio.c` 所在目录 |
| `AVPLAYCORE_OUTPUT_DIR` | Windows：`<SDK>/bin`；其他：`<build>/out` | 产物输出目录 |
| `AVPLAYCORE_ARCH` | 空（跟随工具链） | 声明目标字宽 `32`/`64`，与工具链不符时直接报错 |
| `AVPLAYCORE_STATIC_RUNTIME` | `OFF` | MinGW 加 `-static-libgcc -static-libstdc++`，MSVC 用 `/MT` |
| `AVPLAYCORE_EXTRA_LIBS` | 空 | 链接静态 FFmpeg 时补依赖（`z;bz2;lzma;...`） |
| `AVPLAYCORE_VERIFY_SDK` | `ON` | 配置期编译+链接一次探针，提前拦住架构/CRT 错配 |

平台差异都已处理：Windows 下 DLL 不带 `lib` 前缀但导入库保留（`-lavplaycore` 能直接找到），
MSVC 走 `avplaycore.lib` 惯例；Linux 加 `-fvisibility=hidden` 让 `libexport.h` 的导出属性生效，
并自动链接 miniaudio 需要的 `dl m pthread`（它通过 `dlopen` 加载 ALSA/PulseAudio，
不需要装开发包）；macOS 补 `CoreAudio`/`AudioToolbox`/`CoreFoundation` 框架。
MSVC 下另加 `/utf-8` 并抑制 PIMPL 必然触发的 C4251。

Release 的导出符号表与 qmake 版**完全相同**（70 项，只有公开的六个类，miniaudio 内部符号零泄漏）；
CMake 走标准 Release 旗标（`-O3 -DNDEBUG -s`），比 qmake 的 `-O2` 体积略大，行为一致。

示例程序 `example/qavplayer` 仍然走 qmake（需要 Qt5 Widgets）。

## 使用示例

```cpp
#include "avplaycore.h"
#include "avplayobserver.h"
#include "qaudioframe.h"
#include "qvideoframe.h"

extern "C" {                       // 只有要用原始 AVFrame 时才需要
#include "libavutil/frame.h"
}

struct MyVideo : ObserverVideo
{
    void paintVedio(QVideoFrame frm) override
    {
        if (!frm.isValid())
            return;

        // 一帧描述：布局、色度、位深、色彩元数据、平面地址
        for (int i = 0; i < frm.planeCount(); ++i) {
            const QVideoFrame::Plane p = frm.plane(i);
            // p.data 平面首地址 / p.stride 行字节数 / p.texelRow 一行多少 texel
            // （可直接喂 GL_UNPACK_ROW_LENGTH）/ p.width、p.height 本平面尺寸
        }

        // 需要原始帧时（要 #include <libavutil/frame.h>，且必须是内核用的同版本）：
        const AVFrame *raw = frm.avFrame();   // 借用，零拷贝，所有权仍在 frm
    }
};

struct MyAudio : ObserverAudio
{
    void paintAudio(QAudioFrame frm) override { /* frm.data(0) / samplesPerChannel() */ }
};

struct MyState : ObserverPlay
{
    void notifyFinished() override {}
    void notifyState(int) override {}
    void notifySeekDone(double) override {}
    void notifyDuration(double) override {}
    void notifyError(const std::string &) override { /* UTF-8 */ }
};

MyVideo video;
MyAudio audio;
MyState state;

AVPlayCore core;
core.attachObserverVideo(&video);
core.attachObserverAudio(&audio);
core.attachObserverPlay(&state);
core.play("movie.mp4");     // 第二个参数是起播位置（秒）

// 播放中可调
// core.seek(60.0);  core.pause();  core.setSpeed(1.5);  core.setVolume(80);
// core.setHWDecode(false);   // 默认开启硬解，失败自动回落软解
// core.position();  core.duration();  core.alive();  core.isHWDecode();
```

日志走一条 UTF-8 回调，不暴露内部日志设施：

```cpp
core.setLogHandler([](const char *utf8Msg) {
    fprintf(stderr, "%s\n", utf8Msg);
});
```

## 帧抽象

`QVideoFrame` 不交出 `AVPixelFormat`，调用者不用包含FFMPEG文件，渲染需要的全部信息被拆成四组：

| 维度 | 接口 | 用途 |
|---|---|---|
| 布局 | `layout()` | 决定几张纹理（planar / semi-planar / packed） |
| 色度 | `chroma()` / `chromaSiting()` | shader 里 UV 的采样倍率与取址偏移 |
| 位深 | `bitDepth()` / `sampleScale()` | 选择纹理内部格式、归一化到 [0,1] |
| 色彩 | `colorRange()` / `colorSpace()` / `colorTransfer()` / `colorPrimaries()` / `maxLuminance()` | YUV→RGB 矩阵、full/limited、EOTF（含 PQ/HLG）、色域与峰值亮度 |

`plane(i)` 是上传一张纹理所需的一切：`data`、`stride`、`texelRow`（可直接喂给 `GL_UNPACK_ROW_LENGTH`）、本平面宽高与角色。



如果调用者需要FFMPEG的原始 `AVFrame` 时（转码、抓图、自渲染），需自行包含FFMPEG相关头文件：

```cpp
const AVFrame *raw = frm.avFrame();   // 借用，零拷贝，不要 free / unref
AVFrame       *own = frm.takeFrame(); // 取走，用完自己 av_frame_free
```

`takeFrame()` 只在没人共享这一帧时成功（内核用引用计数判断）；它只搬像素不搬描述 —— 取走后 `pts()` / `serial()` 仍可读，正好用来给这帧打时间戳。读像素需要包含与内核**同版本**的 FFmpeg 头文件。



## 已知限制

- Windows硬解走 D3D11VA，音频后端是 miniaudio（WASAPI / DirectSound / WinMM）
- 内核不做像素格式转换，也没有接 `libswscale`缩放和 YUV转RGB， 由用户渲染端 shader 完成



## 第三方组件

| 组件 | 版本 | 许可 | 说明 |
|---|---|---|---|
| FFmpeg | 5.1 + | **LGPL 2.1+** | 自建最小构建，7.6 MB，无 GPL 组件 |
| miniaudio | 单头文 | MIT-0         | 音频输出后端 |



## License

本仓库自身代码（`avplaycore/` 与 `example/`）采用 **MIT** 许可，全文见 [LICENSE](LICENSE)。

FFmpeg 与 miniaudio 的许可**独立于** MIT，不受本仓库授权影响.
