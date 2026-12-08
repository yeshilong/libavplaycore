#-------------------------------------------------------------------------------
# libavplaycore - audio/video playback core built on FFmpeg + miniaudio
#
# This script lives in the repository ROOT and builds avplaycore/ (plain C++11,
# no Qt), so it works anywhere the FFmpeg SDK does. Supported matrix:
#
#   Windows  x86 / x64   MSVC 2015+                 -> avplaycore.dll  + avplaycore.lib
#   Windows  x86 / x64   MinGW-w64 (GCC/Clang)      -> avplaycore.dll  + libavplaycore.dll.a
#   Linux    x86 / x64 / arm64  GCC/Clang           -> libavplaycore.so.1.0.0 (+ .so.1, .so)
#   macOS    x64 / arm64        Clang               -> libavplaycore.1.0.0.dylib
#
# Every platform/arch combination is built against the FFmpeg SDK *you* point at,
# so pick the matching build (32-bit SDK for a 32-bit toolchain, and so on):
#
#   cmake -S . -B build-cmake/win64 -G "Visual Studio 17 2022" -A x64     ^
#         -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-msvc-x64
#
#   cmake -S . -B build-cmake/win32 -G "MinGW Makefiles"                  ^
#         -DAVPLAYCORE_FFMPEG_ROOT=D:/sdk/ffmpeg-5.1.2-mingw32
#
#   cmake -S . -B build-cmake/linux64 -DCMAKE_BUILD_TYPE=Release         ^
#         -DAVPLAYCORE_FFMPEG_ROOT=/usr/local
#
# The FFmpeg SDK must contain include/ (headers), lib/ (import or static
# libraries) and, on Windows, the runtime DLLs. lib/ is probed automatically
# (.lib, .dll.a, .so, .a); override the location with AVPLAYCORE_FFMPEG_LIBDIR.
#-------------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)

project(avplaycore
        VERSION 1.0.0
        DESCRIPTION "Audio/video playback core on top of FFmpeg and miniaudio"
        LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

#------------------------------------------------------------------ toolchain
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(AVPLAYCORE_BITS 64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(AVPLAYCORE_BITS 32)
else()
    # CMAKE_SIZEOF_VOID_P comes from an ABI probe that a cross-compiling
    # toolchain cannot always run. Ask the compiler for its target triple
    # instead: that is the architecture the objects are produced for, which is
    # exactly what the FFmpeg SDK has to match.
    set(AVPLAYCORE_BITS "unknown")
    if(CMAKE_C_COMPILER)
        execute_process(COMMAND "${CMAKE_C_COMPILER}" -dumpmachine
                        OUTPUT_VARIABLE _triple
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_QUIET
                        RESULT_VARIABLE _triple_rc)
        if(_triple_rc EQUAL 0 AND _triple)
            set(_triple64 "^(x86_64|amd64|aarch64|arm64|mips64|mips64el|ppc64|ppc64le|powerpc64|riscv64|s390x|loongarch64)")
            set(_triple32 "^(i[3-6]86|arm|armv[4-8]|mips|mipsel|ppc|powerpc|riscv32|s390|loongarch32)")
            if(_triple MATCHES "${_triple64}")
                set(AVPLAYCORE_BITS 64)
            elseif(_triple MATCHES "${_triple32}")
                set(AVPLAYCORE_BITS 32)
            endif()
            unset(_triple64)
            unset(_triple32)
        endif()
        unset(_triple)
        unset(_triple_rc)
    endif()
endif()

if(NOT CMAKE_SYSTEM_PROCESSOR)
    set(CMAKE_SYSTEM_PROCESSOR "unknown")
endif()

if(MSVC)
    set(AVPLAYCORE_TOOLCHAIN "MSVC ${MSVC_VERSION}")
elseif(MINGW)
    set(AVPLAYCORE_TOOLCHAIN "MinGW-w64 (${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION})")
else()
    set(AVPLAYCORE_TOOLCHAIN "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
endif()

#------------------------------------------------------------------ options
# The sources, public headers and .pro file stay in avplaycore/; only this build
# script moved up to the root, so `cmake -S . -B <dir>` works out of the box.
set(AVPLAYCORE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/avplaycore")
if(NOT EXISTS "${AVPLAYCORE_SOURCE_DIR}/avplaycore.h")
    string(CONCAT _msg
        "avplaycore.h not found under '${AVPLAYCORE_SOURCE_DIR}'.\n"
        "This CMakeLists.txt must stay in the repository root, next to the avplaycore/ "
        "directory. Point -S at the directory that contains it.")
    message(FATAL_ERROR "${_msg}")
endif()

set(AVPLAYCORE_ARCH ""
    CACHE STRING "Assert the target word size (32 or 64). Empty = whatever the toolchain defaults to")
set_property(CACHE AVPLAYCORE_ARCH PROPERTY STRINGS "" 32 64)

set(AVPLAYCORE_FFMPEG_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/ffmpeg"
    CACHE PATH "FFmpeg SDK root: must contain include/, lib/ and (on Windows) bin/")

set(AVPLAYCORE_FFMPEG_LIBDIR
    ""
    CACHE PATH "Directory holding the FFmpeg libraries. Empty = auto-probe under <root>")

set(AVPLAYCORE_OUTPUT_DIR
    ""
    CACHE PATH "Where the runtime and import libraries are written. Empty = the platform default")

set(AVPLAYCORE_MINIAUDIO_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/miniaudio"
    CACHE PATH "Directory holding miniaudio.h and miniaudio.c")

set(AVPLAYCORE_COMPONENTS
    "avdevice;avfilter;avformat;avcodec;swresample;avutil"
    CACHE STRING "FFmpeg libraries to link, in dependency order")

set(AVPLAYCORE_EXTRA_LIBS "" CACHE STRING
    "Extra libraries appended to the link line (z, bz2, lzma, ws2_32, secur32, ...); only needed for a static FFmpeg")

set(AVPLAYCORE_STATIC_RUNTIME OFF CACHE BOOL
    "Link the C/C++ runtime statically (MinGW: -static-libgcc -static-libstdc++, MSVC: /MT)")

set(AVPLAYCORE_SYSTEM_LIBS ON CACHE BOOL
    "Append the platform libraries miniaudio needs (dl, m, pthread / CoreAudio frameworks)")

set(AVPLAYCORE_VERIFY_SDK ON CACHE BOOL
    "Compile and link a probe against the FFmpeg SDK at configure time to catch ABI mismatches")

#------------------------------------------------------------ arch assertion
# The word size is a property of the toolchain, not of a compiler flag, so this
# only cross-checks the request against reality instead of silently switching.
if(AVPLAYCORE_ARCH)
    if(NOT AVPLAYCORE_ARCH MATCHES "^(32|64)$")
        message(FATAL_ERROR "AVPLAYCORE_ARCH must be 32 or 64, got '${AVPLAYCORE_ARCH}'.")
    endif()
    if(AVPLAYCORE_BITS STREQUAL "unknown")
        message(WARNING
            "Cannot verify AVPLAYCORE_ARCH=${AVPLAYCORE_ARCH}: the toolchain did not report a "
            "word size. Continuing without the check.")
    elseif(NOT AVPLAYCORE_ARCH STREQUAL "${AVPLAYCORE_BITS}")
        if(MSVC)
            set(_hint "Select the architecture through the generator: -A Win32 or -A x64.")
        elseif(MINGW)
            string(CONCAT _hint
                "Use a ${AVPLAYCORE_ARCH}-bit MinGW toolchain (i686-w64-mingw32-g++ for "
                "32-bit), or pass -DCMAKE_C_FLAGS=-m${AVPLAYCORE_ARCH} "
                "-DCMAKE_CXX_FLAGS=-m${AVPLAYCORE_ARCH} when the toolchain is multilib.")
        else()
            string(CONCAT _hint
                "Use a ${AVPLAYCORE_ARCH}-bit toolchain, or pass "
                "-DCMAKE_C_FLAGS=-m${AVPLAYCORE_ARCH} "
                "-DCMAKE_CXX_FLAGS=-m${AVPLAYCORE_ARCH} when the toolchain is multilib.")
        endif()
        # Adjacent quoted arguments are a list, not a concatenation; string(CONCAT)
        # is the only way to build one string across several source lines.
        string(CONCAT _msg
            "Requested a ${AVPLAYCORE_ARCH}-bit build but the selected toolchain "
            "produces ${AVPLAYCORE_BITS}-bit objects.\n"
            "${_hint}")
        message(FATAL_ERROR "${_msg}")
    endif()
endif()

#------------------------------------------------------------- FFmpeg SDK
if(NOT EXISTS "${AVPLAYCORE_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    string(CONCAT _msg
        "FFmpeg headers not found under '${AVPLAYCORE_FFMPEG_ROOT}/include'.\n"
        "Pass -DAVPLAYCORE_FFMPEG_ROOT=<path-to-a-matching-ffmpeg-sdk>.")
    message(FATAL_ERROR "${_msg}")
endif()
if(NOT EXISTS "${AVPLAYCORE_MINIAUDIO_DIR}/miniaudio.c")
    string(CONCAT _msg
        "miniaudio not found under '${AVPLAYCORE_MINIAUDIO_DIR}'.\n"
        "Pass -DAVPLAYCORE_MINIAUDIO_DIR=<path-to-miniaudio>.")
    message(FATAL_ERROR "${_msg}")
endif()

# The version string lives in ffversion.h on every official build; distros that
# patch it out still ship libavutil/version.h, so fall back to the major number.
set(AVPLAYCORE_FFMPEG_VERSION "unknown")
if(EXISTS "${AVPLAYCORE_FFMPEG_ROOT}/include/libavutil/ffversion.h")
    file(STRINGS "${AVPLAYCORE_FFMPEG_ROOT}/include/libavutil/ffversion.h" _line
         REGEX "^#define[ \t]+FFMPEG_VERSION")
    if(_line MATCHES "\"([^\"]+)\"")
        set(AVPLAYCORE_FFMPEG_VERSION "${CMAKE_MATCH_1}")
    endif()
endif()
if(AVPLAYCORE_FFMPEG_VERSION STREQUAL "unknown" AND
   EXISTS "${AVPLAYCORE_FFMPEG_ROOT}/include/libavcodec/version_major.h")
    file(STRINGS "${AVPLAYCORE_FFMPEG_ROOT}/include/libavcodec/version_major.h" _line
         REGEX "^#define[ \t]+LIBAVCODEC_VERSION_MAJOR")
    if(_line MATCHES "[ \t]+([0-9]+)")
        set(AVPLAYCORE_FFMPEG_VERSION "libavcodec ${CMAKE_MATCH_1}.x")
    endif()
endif()

#---------------------------------------------------------------- lib lookup
# Resolve every FFmpeg library to an absolute path. Letting the linker fish the
# names out of a -L directory hides the real problem when the SDK is for the
# wrong architecture; here we can name the directory we searched.
function(_avplaycore_find_ffmpeg_lib name out_var)
    set(_dirs "")
    if(AVPLAYCORE_FFMPEG_LIBDIR)
        list(APPEND _dirs "${AVPLAYCORE_FFMPEG_LIBDIR}")
    endif()
    list(APPEND _dirs
        "${AVPLAYCORE_FFMPEG_ROOT}/lib"
        "${AVPLAYCORE_FFMPEG_ROOT}/lib64"
        "${AVPLAYCORE_FFMPEG_ROOT}/bin")

    # Highest priority first. The MSVC and MinGW import libraries are both valid
    # for either toolchain, but prefer the native one so the SDK looks familiar.
    if(MSVC)
        set(_candidates
            "${name}.lib"
            "lib${name}.lib"
            "lib${name}.dll.a"
            "${name}.dll.a"
            "lib${name}.so"
            "lib${name}.a")
    else()
        set(_candidates
            "lib${name}.dll.a"
            "${name}.dll.a"
            "${name}.lib"
            "lib${name}.so"
            "lib${name}.a"
            "${name}.a")
    endif()

    foreach(_dir IN LISTS _dirs)
        if(NOT IS_DIRECTORY "${_dir}")
            continue()
        endif()
        foreach(_f IN LISTS _candidates)
            if(EXISTS "${_dir}/${_f}")
                set(${out_var} "${_dir}/${_f}" PARENT_SCOPE)
                return()
            endif()
        endforeach()
        # Versioned ELF/Mach-O names: libavcodec.so.59 / libavcodec.59.dylib
        file(GLOB _versioned "${_dir}/lib${name}.so.[0-9]*" "${_dir}/lib${name}.[0-9]*.dylib")
        if(_versioned)
            list(GET _versioned 0 _first)
            set(${out_var} "${_first}" PARENT_SCOPE)
            return()
        endif()
    endforeach()

    set(${out_var} "" PARENT_SCOPE)
endfunction()

set(AVPLAYCORE_FFMPEG_LIBS "")
set(_missing "")
foreach(_component IN LISTS AVPLAYCORE_COMPONENTS)
    _avplaycore_find_ffmpeg_lib(${_component} _lib)
    if(_lib)
        list(APPEND AVPLAYCORE_FFMPEG_LIBS "${_lib}")
    else()
        list(APPEND _missing "${_component}")
    endif()
endforeach()

if(_missing)
    string(CONCAT _msg
        "Cannot find the FFmpeg libraries: ${_missing}\n"
        "Searched '${AVPLAYCORE_FFMPEG_LIBDIR}' (AVPLAYCORE_FFMPEG_LIBDIR) and "
        "'${AVPLAYCORE_FFMPEG_ROOT}/lib', '.../lib64', '.../bin'.\n"
        "Accepted file names: lib<name>.dll.a, <name>.lib, lib<name>.so*, lib<name>.a.\n"
        "Trim the list with -DAVPLAYCORE_COMPONENTS=... if your FFmpeg build lacks some of them.")
    message(FATAL_ERROR "${_msg}")
endif()

# A static FFmpeg needs its transitive dependencies on the link line; say so
# rather than letting the user decode a wall of undefined references.
foreach(_lib IN LISTS AVPLAYCORE_FFMPEG_LIBS)
    if(_lib MATCHES "\\.a$" AND NOT _lib MATCHES "\\.dll\\.a$")
        set(AVPLAYCORE_FFMPEG_STATIC TRUE)
    endif()
endforeach()
if(AVPLAYCORE_FFMPEG_STATIC AND NOT AVPLAYCORE_EXTRA_LIBS)
    string(CONCAT _msg
        "The FFmpeg libraries look static (plain .a). Shared FFmpeg builds are the "
        "supported default; a static one usually needs "
        "-DAVPLAYCORE_EXTRA_LIBS=\"z;bz2;lzma;m;...\" or the link step will fail.")
    message(WARNING "${_msg}")
endif()

#------------------------------------------------------------------- target
set(AVPLAYCORE_PUBLIC_HEADERS
    ${AVPLAYCORE_SOURCE_DIR}/libexport.h
    ${AVPLAYCORE_SOURCE_DIR}/avplaycore.h
    ${AVPLAYCORE_SOURCE_DIR}/avplayobserver.h
    ${AVPLAYCORE_SOURCE_DIR}/qaudioframe.h
    ${AVPLAYCORE_SOURCE_DIR}/qvideoframe.h)

set(AVPLAYCORE_SOURCES
    ${AVPLAYCORE_SOURCE_DIR}/src/audiooutput.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/avlog.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/avplaycore.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/decodeaudio.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/decodestream.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/decodevideo.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/qaudioframe.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/qavcontext.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/qavpacket.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/queueframe.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/queuepacket.cpp
    ${AVPLAYCORE_SOURCE_DIR}/src/qvideoframe.cpp
    "${AVPLAYCORE_MINIAUDIO_DIR}/miniaudio.c")

set(AVPLAYCORE_PRIVATE_HEADERS
    ${AVPLAYCORE_SOURCE_DIR}/src/audiooutput.h
    ${AVPLAYCORE_SOURCE_DIR}/src/avlog.h
    ${AVPLAYCORE_SOURCE_DIR}/src/decodeaudio.h
    ${AVPLAYCORE_SOURCE_DIR}/src/decodebase.h
    ${AVPLAYCORE_SOURCE_DIR}/src/decodestream.h
    ${AVPLAYCORE_SOURCE_DIR}/src/decodevideo.h
    ${AVPLAYCORE_SOURCE_DIR}/src/ffmpegptr.h
    ${AVPLAYCORE_SOURCE_DIR}/src/qavcontext.h
    ${AVPLAYCORE_SOURCE_DIR}/src/qavpacket.h
    ${AVPLAYCORE_SOURCE_DIR}/src/queueframe.h
    ${AVPLAYCORE_SOURCE_DIR}/src/queuepacket.h
    ${AVPLAYCORE_SOURCE_DIR}/src/taskthread.h)

add_library(avplaycore SHARED
    ${AVPLAYCORE_SOURCES}
    ${AVPLAYCORE_PUBLIC_HEADERS}
    ${AVPLAYCORE_PRIVATE_HEADERS})

add_library(avplaycore::avplaycore ALIAS avplaycore)

target_include_directories(avplaycore
    PUBLIC
        $<BUILD_INTERFACE:${AVPLAYCORE_SOURCE_DIR}>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${AVPLAYCORE_SOURCE_DIR}/src
        ${AVPLAYCORE_MINIAUDIO_DIR}
        ${AVPLAYCORE_FFMPEG_ROOT}/include)

# AVPLAYCORE_LIBRARY flips LIBAVPLAYCORE to __declspec(dllexport) (see libexport.h)
target_compile_definitions(avplaycore PRIVATE AVPLAYCORE_LIBRARY)

#------------------------------------------------------------- platform bits
if(WIN32)
    target_compile_definitions(avplaycore PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    # miniaudio loads ALSA/PulseAudio through dlopen, so only libdl is required -
    # no ALSA/PulseAudio development headers.
    target_compile_definitions(avplaycore PRIVATE _FILE_OFFSET_BITS=64)
endif()

if(MSVC)
    # C4251: exported classes hold a std::shared_ptr<DataPrivate> member. The
    # pointee is private and the deleter is captured where the pointer is built,
    # so clients never need the complete type - the warning is structural noise.
    target_compile_options(avplaycore PRIVATE /W3 /utf-8 /wd4251)
    target_compile_definitions(avplaycore PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(AVPLAYCORE_STATIC_RUNTIME)
        set_property(TARGET avplaycore PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
else()
    target_compile_options(avplaycore PRIVATE -Wall -Wextra)
    if(NOT WIN32)
        # libexport.h relies on visibility("default"); without this every internal
        # symbol - miniaudio included - would end up in the export table.
        target_compile_options(avplaycore PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
    endif()
endif()

if(MINGW)
    # Same as Qt's win32-g++ spec: do not re-export inline members.
    target_compile_options(avplaycore PRIVATE -fno-keep-inline-dllexport)
    # qmake's release spec strips the binary; keep the same footprint.
    target_link_options(avplaycore PRIVATE "$<$<CONFIG:Release>:-s>")
endif()

# GCC/Clang front end: drop the dependency on libstdc++/libgcc_s so the shipped
# .dll/.so only needs the system C library. Not applicable to macOS/libc++.
if(AVPLAYCORE_STATIC_RUNTIME AND NOT MSVC AND NOT APPLE)
    target_link_options(avplaycore PRIVATE -static-libgcc -static-libstdc++)
endif()

#----------------------------------------------------------- system libraries
set(AVPLAYCORE_PLATFORM_LIBS "")
if(AVPLAYCORE_SYSTEM_LIBS)
    if(WIN32)
        # miniaudio reaches WASAPI/DirectSound/WinMM through run-time lookup, so
        # ole32/dsound/winmm are deliberately absent from the DLL import table.
        # A *static* FFmpeg does need the winsock/crypto stack; add it via
        # AVPLAYCORE_EXTRA_LIBS if you link one.
    elseif(APPLE)
        list(APPEND AVPLAYCORE_PLATFORM_LIBS
            "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
    else()
        # dl -> dlopen of ALSA/PulseAudio, m -> math, pthread -> miniaudio threads
        list(APPEND AVPLAYCORE_PLATFORM_LIBS dl m pthread)
    endif()
endif()

#------------------------------------------------------------------ FFmpeg link
# Absolute paths, so the linker cannot pick up a look-alike library from a
# system directory that happens to be in the search path.
target_link_libraries(avplaycore PRIVATE
    ${AVPLAYCORE_FFMPEG_LIBS}
    ${AVPLAYCORE_PLATFORM_LIBS}
    ${AVPLAYCORE_EXTRA_LIBS})

#------------------------------------------------------------------ SDK probe
# One compile+link against the SDK catches the single most common mistake: a
# 32-bit toolchain pointed at a 64-bit SDK (or the other way round). The link
# then fails with hundreds of undefined symbols that say nothing about the cause.
if(AVPLAYCORE_VERIFY_SDK)
    include(CheckCSourceCompiles)
    set(CMAKE_REQUIRED_INCLUDES "${AVPLAYCORE_FFMPEG_ROOT}/include")
    set(CMAKE_REQUIRED_LIBRARIES ${AVPLAYCORE_FFMPEG_LIBS} ${AVPLAYCORE_PLATFORM_LIBS})
    check_c_source_compiles("
        #include <libavcodec/avcodec.h>
        #include <libavformat/avformat.h>
        int main(void) { return (int)(avcodec_version() & 0) + (int)(avformat_version() & 0); }
    " AVPLAYCORE_SDK_PROBE_OK)
    unset(CMAKE_REQUIRED_INCLUDES)
    unset(CMAKE_REQUIRED_LIBRARIES)

    if(NOT AVPLAYCORE_SDK_PROBE_OK)
        # Joined with ", " on one logical line: message(FATAL_ERROR) inserts a
        # blank line after every embedded newline, so hand-made line breaks turn
        # a six-library list into twelve lines. Letting CMake wrap at the commas
        # gives one path per line with no gaps.
        string(REPLACE ";" ", " _liblist "${AVPLAYCORE_FFMPEG_LIBS}")
        string(CONCAT _msg
            "The FFmpeg SDK at '${AVPLAYCORE_FFMPEG_ROOT}' does not link with this toolchain.\n"
            "Toolchain : ${AVPLAYCORE_TOOLCHAIN}, ${AVPLAYCORE_BITS}-bit\n"
            "Libraries : ${_liblist}\n"
            "Most likely an architecture or C-runtime mismatch: a 32-bit toolchain cannot "
            "consume a 64-bit SDK, an x64 toolchain needs x64 libraries, and MinGW cannot "
            "link libraries built against the MSVC runtime.\n"
            "Re-run cmake with a matching SDK, or pass -DAVPLAYCORE_VERIFY_SDK=OFF to skip "
            "this check.")
        message(FATAL_ERROR "${_msg}")
    endif()
endif()

#------------------------------------------------------------ output naming
if(NOT AVPLAYCORE_OUTPUT_DIR)
    if(WIN32)
        # Keep the historical layout so example/qavplayer finds the DLLs next to it.
        set(AVPLAYCORE_OUTPUT_DIR "${AVPLAYCORE_FFMPEG_ROOT}/bin")
    else()
        set(AVPLAYCORE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/out")
    endif()
    set(AVPLAYCORE_OUTPUT_DIR "${AVPLAYCORE_OUTPUT_DIR}" CACHE PATH
        "Where the runtime and import libraries are written" FORCE)
endif()

set_target_properties(avplaycore PROPERTIES
    OUTPUT_NAME               avplaycore
    DEBUG_POSTFIX             "d"      # avplaycored.dll / libavplaycored.so, as the qmake build
    CXX_STANDARD              11
    CXX_STANDARD_REQUIRED     ON
    CXX_EXTENSIONS            OFF
    C_STANDARD                99
    RUNTIME_OUTPUT_DIRECTORY  "${AVPLAYCORE_OUTPUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY  "${AVPLAYCORE_OUTPUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY  "${AVPLAYCORE_OUTPUT_DIR}")

if(WIN32)
    # MinGW would otherwise emit libavplaycore.dll; Windows consumers expect
    # avplaycore.dll. The import library DOES keep its lib prefix, because that is
    # what -lavplaycore resolves to (libavplaycore.dll.a).
    set_target_properties(avplaycore PROPERTIES
        PREFIX        ""
        IMPORT_PREFIX "lib")
    if(MSVC)
        # MSVC's own convention: avplaycore.dll + avplaycore.lib
        set_target_properties(avplaycore PROPERTIES IMPORT_PREFIX "" IMPORT_SUFFIX ".lib")
    endif()
else()
    # libavplaycore.so.1.0.0 plus the .so.1 and .so symlinks, the usual ELF way.
    set_target_properties(avplaycore PROPERTIES
        PREFIX   "lib"
        VERSION  "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}")
endif()

if(MSVC)
    # Keep the same output layout for every configuration of a multi-config generator.
    foreach(_cfg ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER "${_cfg}" _CFG)
        set_target_properties(avplaycore PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_CFG} "${AVPLAYCORE_OUTPUT_DIR}"
            LIBRARY_OUTPUT_DIRECTORY_${_CFG} "${AVPLAYCORE_OUTPUT_DIR}"
            ARCHIVE_OUTPUT_DIRECTORY_${_CFG} "${AVPLAYCORE_OUTPUT_DIR}")
    endforeach()
endif()

#------------------------------------------------------------------- install
include(GNUInstallDirs)

install(TARGETS avplaycore
        RUNTIME       DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY       DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE       DESTINATION ${CMAKE_INSTALL_LIBDIR})

install(FILES ${AVPLAYCORE_PUBLIC_HEADERS}
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/avplaycore)

#--------------------------------------------------------------------- status
message(STATUS "avplaycore ${PROJECT_VERSION}")
if(AVPLAYCORE_BITS STREQUAL "unknown")
    message(STATUS "  platform   : ${CMAKE_SYSTEM_NAME} / ${CMAKE_SYSTEM_PROCESSOR} / word size not reported")
else()
    message(STATUS "  platform   : ${CMAKE_SYSTEM_NAME} / ${CMAKE_SYSTEM_PROCESSOR} / ${AVPLAYCORE_BITS}-bit")
endif()
message(STATUS "  toolchain  : ${AVPLAYCORE_TOOLCHAIN}")
message(STATUS "  build type : ${CMAKE_BUILD_TYPE}${CMAKE_CONFIGURATION_TYPES}")
message(STATUS "  FFmpeg SDK : ${AVPLAYCORE_FFMPEG_ROOT} (${AVPLAYCORE_FFMPEG_VERSION})")
foreach(_lib IN LISTS AVPLAYCORE_FFMPEG_LIBS)
    message(STATUS "               ${_lib}")
endforeach()
message(STATUS "  sources    : ${AVPLAYCORE_SOURCE_DIR}")
message(STATUS "  miniaudio  : ${AVPLAYCORE_MINIAUDIO_DIR}")
message(STATUS "  output dir : ${AVPLAYCORE_OUTPUT_DIR}")
