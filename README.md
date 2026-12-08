# libavplaycore

**English** | [简体中文](README.zh-CN.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

A C++ audio/video playback core for FFmpeg, packaged as a dynamic library. The core depends on nothing but C++11 and FFmpeg. It hands **decoded frames** to the upper layer through callbacks.

<p align="center">
  <img src="docs/screenshot.jpg" width="820"
       alt="The QAVPlayer sample window: video area on top, seek bar, transport controls and audio spectrum below">
</p>

*The bundled `QAVPlayer` sample: seek bar, transport controls, live audio spectrum and a fullscreen toggle.*

## Features

- **Three-stage pipeline**: packet reading / decoding / output each run on their own thread,
  decoupled by queues, so one stage stalling never blocks the others
- **D3D11VA hardware decoding** with DXVA2 as fallback; HEVC 10-bit (P010) supported
- **Audio-master clock**: when audio is present the audio clock is authoritative and video is
  aligned by PTS with frame dropping / waiting; video-only files fall back to a free-running
  video clock
- **Seek / speed / volume / pause**: seeking uses a `serial` (pipeline generation) to discard
  stale frames, so a mid-playback jump never flashes a frame from the previous position
- **Closed frame description**: `AVPixelFormat` is never exposed. Instead the description is split
  into orthogonal axes — layout / chroma / bit depth / colour metadata — so a renderer does not
  need to understand 200+ pixel formats
- No Qt dependency in the core; the public surface is just value-semantic frame handles,
  observer callbacks and one UTF-8 log callback

## Architecture

The three observers are implemented by the upper layer; the core only calls back at the right time:

| Observer | Callbacks | Notes |
|---|---|---|
| `ObserverVideo` | `paintVedio(QVideoFrame)` | Called on the decode thread; the frame is handed over by value, the receiver owns it |
| `ObserverAudio` | `paintAudio(QAudioFrame)` | Same, but the audio frame is already resampled to the device format |
| `ObserverPlay` | `notifyState` / `notifyFinished` / `notifySeekDone` / `notifyDuration` / `notifyError` | Playback state, duration, seek completion, errors (UTF-8) |



## Building the core with Qt

Copy the FFmpeg dependency files into `3rdparty/ffmpeg/`.

Open the `libavplaycore.pro` project with Qt 5's Qt Creator.

Everything lands in `3rdparty/ffmpeg/bin/`:

- `avplaycore.dll` / `avplaycored.dll` (the core)
- `QAVPlayer.exe` (the sample)

### Building the core with CMake (optional, cross-platform)

Builds the avplaycore core only; it is plain C++11.

| Platform | Arch | Toolchain | Output |
|---|---|---|---|
| Windows | x86 / x64 | MSVC 2015+ | `avplaycore.dll` + `avplaycore.lib` |
| Windows | x86 / x64 | MinGW-w64 / clang | `avplaycore.dll` + `libavplaycore.dll.a` |
| Linux | x86 / x64 / arm64 | GCC / Clang | `libavplaycore.so.1.0.0` (plus `.so.1` and `.so` symlinks) |
| macOS | x64 / arm64 | Clang | `libavplaycore.1.0.0.dylib` |

You pick the FFmpeg version and platform yourself: prepare one SDK per target platform/arch and
point `AVPLAYCORE_FFMPEG_ROOT` at it. CMake searches `<SDK>/lib`, `lib64` and `bin` in the order
`lib<name>.dll.a` -> `<name>.lib` -> `lib<name>.so*` -> `lib<name>.a`.

```bash
# Windows / MSVC x64
cmake -S . -B build-cmake/win-msvc64 -G "Visual Studio 17 2022" -A x64 \
      -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-msvc-x64
cmake --build build-cmake/win-msvc64 --config Release

# Windows / MinGW x64 (for 32-bit use mingw730_32 plus a 32-bit SDK)
cmake -S . -B build-cmake/win-mingw64 -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release \
      -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-mingw64
cmake --build build-cmake/win-mingw64 -j8

# Linux x64 (point ROOT at /usr when using distro packages)
cmake -S . -B build-cmake/linux64 -DCMAKE_BUILD_TYPE=Release \
      -DAVPLAYCORE_FFMPEG_ROOT=/usr/local
cmake --build build-cmake/linux64 -j8
```

Common variables:

| Variable | Default | Purpose |
|---|---|---|
| `AVPLAYCORE_FFMPEG_ROOT` | `3rdparty/ffmpeg` | FFmpeg SDK root (`include/`, `lib/`; `bin/` too on Windows) |
| `AVPLAYCORE_FFMPEG_LIBDIR` | auto-detected | Library directory, for non-standard SDK layouts |
| `AVPLAYCORE_COMPONENTS` | `avdevice;avfilter;avformat;avcodec;swresample;avutil` | Trim the list when a stripped FFmpeg lacks one of them |
| `AVPLAYCORE_MINIAUDIO_DIR` | `3rdparty/miniaudio` | Directory holding `miniaudio.h` / `miniaudio.c` |
| `AVPLAYCORE_OUTPUT_DIR` | Windows: `<SDK>/bin`; otherwise `<build>/out` | Where the artefacts go |
| `AVPLAYCORE_ARCH` | empty (follow the toolchain) | Declare the target word size, `32` or `64`; fails fast on a mismatch |
| `AVPLAYCORE_STATIC_RUNTIME` | `OFF` | MinGW: `-static-libgcc -static-libstdc++`; MSVC: `/MT` |
| `AVPLAYCORE_EXTRA_LIBS` | empty | Extra deps when linking a static FFmpeg (`z;bz2;lzma;...`) |
| `AVPLAYCORE_VERIFY_SDK` | `ON` | One compile+link probe at configure time that catches arch/CRT mismatches early |

Platform differences are already handled: on Windows the DLL has no `lib` prefix while the import
library keeps it (so `-lavplaycore` just works), and MSVC follows the `avplaycore.lib` convention;
on Linux `-fvisibility=hidden` makes the `libexport.h` attributes meaningful, and `dl m pthread`
(miniaudio `dlopen`s ALSA/PulseAudio, so no dev packages are needed) are linked automatically;
on macOS the `CoreAudio` / `AudioToolbox` / `CoreFoundation` frameworks are added. MSVC also gets
`/utf-8` and C4251 suppressed, which PIMPL triggers by construction.

The Release export table is **identical** to the qmake build (70 entries, all within the six public
classes, zero miniaudio internals leaking out). CMake uses the standard Release flags
(`-O3 -DNDEBUG -s`), so the binary is slightly larger than qmake's `-O2` build but behaves the same.

The sample `example/qavplayer` still uses qmake (it needs Qt5 Widgets).

## Usage

```cpp
#include "avplaycore.h"
#include "avplayobserver.h"
#include "qaudioframe.h"
#include "qvideoframe.h"

extern "C" {                       // only needed for raw AVFrame access
#include "libavutil/frame.h"
}

struct MyVideo : ObserverVideo
{
    void paintVedio(QVideoFrame frm) override
    {
        if (!frm.isValid())
            return;

        // One frame description: layout, chroma, bit depth, colour metadata, plane addresses
        for (int i = 0; i < frm.planeCount(); ++i) {
            const QVideoFrame::Plane p = frm.plane(i);
            // p.data is the plane base pointer, p.stride the row size in bytes,
            // p.texelRow how many texels a row holds (feed it to GL_UNPACK_ROW_LENGTH),
            // p.width / p.height the size of this plane
        }

        // If you need the raw frame (requires <libavutil/frame.h>, and the exact
        // same FFmpeg version the core was built against):
        const AVFrame *raw = frm.avFrame();   // borrowed, zero-copy, still owned by frm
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
core.play("movie.mp4");     // the second argument is the start position in seconds

// Adjustable during playback
// core.seek(60.0);  core.pause();  core.setSpeed(1.5);  core.setVolume(80);
// core.setHWDecode(false);   // hardware decoding is on by default, falls back to software
// core.position();  core.duration();  core.alive();  core.isHWDecode();
```

Logging goes through a single UTF-8 callback; no internal logging machinery is exposed:

```cpp
core.setLogHandler([](const char *utf8Msg) {
    fprintf(stderr, "%s\n", utf8Msg);
});
```

## Frame abstraction

`QVideoFrame` never hands out an `AVPixelFormat` and callers do not need to include any FFmpeg
header; everything a renderer needs is split into four groups:

| Axis | Interface | Purpose |
|---|---|---|
| Layout | `layout()` | How many textures (planar / semi-planar / packed) |
| Chroma | `chroma()` / `chromaSiting()` | UV sampling ratio and address offset in the shader |
| Bit depth | `bitDepth()` / `sampleScale()` | Picking the texture internal format, normalising to [0,1] |
| Colour | `colorRange()` / `colorSpace()` / `colorTransfer()` / `colorPrimaries()` / `maxLuminance()` | YUV->RGB matrix, full/limited range, EOTF (incl. PQ/HLG), gamut and peak luminance |

`plane(i)` is everything needed to upload one texture: `data`, `stride`, `texelRow` (ready for
`GL_UNPACK_ROW_LENGTH`), the size of this plane and its role.

If you need FFmpeg's raw `AVFrame` (transcoding, snapshots, custom rendering), include the FFmpeg
headers yourself:

```cpp
const AVFrame *raw = frm.avFrame();   // borrowed, zero-copy, do not free / unref
AVFrame       *own = frm.takeFrame(); // takes it over; you av_frame_free it
```

`takeFrame()` only succeeds when nobody else shares the frame (the core decides via the reference
count), and it moves only the pixels, not the description — `pts()` / `serial()` stay readable,
which is exactly what you want for stamping this frame. Reading the pixels requires FFmpeg headers
of the **same version** the core was built against.

## Known limitations

- On Windows, hardware decoding goes through D3D11VA and the audio backend is miniaudio
  (WASAPI / DirectSound / WinMM)
- The core does no pixel format conversion and does not link `libswscale`: scaling and YUV->RGB are
  done by the user's renderer shader

## Third-party components

| Component | Version | License | Notes |
|---|---|---|---|
| FFmpeg | 5.1+ | **LGPL 2.1+** | Minimal self-built, 7.6 MB, no GPL components |
| miniaudio | single header | MIT-0 | Audio output backend |

## License

The code in this repository (`avplaycore/` and `example/`) is **MIT** licensed; see [LICENSE](LICENSE).

FFmpeg and miniaudio are licensed **independently** of MIT and are unaffected by this project's grant.
