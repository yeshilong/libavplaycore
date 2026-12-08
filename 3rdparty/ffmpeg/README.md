# FFmpeg SDK drop-in directory

This folder is where the build systems look for the FFmpeg SDK by default
(`AVPLAYCORE_FFMPEG_ROOT`, see the top-level `CMakeLists.txt`, and `PATH_FFMPEG`
in `avplaycore/avplaycore.pro`).

```
3rdparty/ffmpeg/
├── include/     FFmpeg headers - committed, so the project builds out of the box
├── lib/         import libraries - NOT committed (empty placeholder)
└── bin/         runtime DLLs and the build output - NOT committed (empty placeholder)
```

## What you have to provide

Only `include/` ships with the repository (FFmpeg 5.1.2, MinGW 64-bit headers,
1.6 MB). The import libraries and runtime DLLs are ~40 MB of binaries, so they
are deliberately excluded - see `.gitignore`.

Put the SDK for your target platform here:

| Platform | `lib/` needs | `bin/` needs |
|---|---|---|
| MinGW x86 / x64 | `libavcodec.dll.a` … `libavutil.dll.a` | `avcodec-59.dll` … `avutil-57.dll` |
| MSVC x86 / x64 | `avcodec.lib` … `avutil.lib` | the same DLLs |
| Linux | `libavcodec.so*` | not used |

Headers in `include/` must be the **same version** as the libraries, otherwise
`avcodec_version()` and struct layouts disagree.

To keep several platforms side by side, do not overwrite this directory - point
the build at one SDK per platform instead:

```bash
cmake -S . -B build-cmake/win-mingw64 -G "MinGW Makefiles" \
      -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-mingw64
```

## License

FFmpeg is licensed under the **LGPL 2.1 or later** (see
<https://ffmpeg.org/legal.html>). It is *not* covered by this repository's MIT
license.

- The headers in `include/` come from an unmodified upstream build with no
  `--enable-gpl` and no GPL-only components (no x264/x265/libfdk-aac).
- If you redistribute binaries (your executable plus the FFmpeg DLLs), LGPL 2.1+
  requires that you keep the FFmpeg copyright notice, state which FFmpeg version
  and configuration you used, and offer a way to obtain the corresponding
  source. Linking dynamically against the DLLs satisfies the "replaceable
  library" requirement.
