# 上游项目（Upstream project）

本仓库是上游项目 [webrtc-audio-processing](https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing)
的下游分支（fork）。上游把 [WebRTC](https://webrtc.googlesource.com/src) 的 AudioProcessing
模块整理成便于 Linux 发行版打包的形式，**库本身的功能与 API 以上游为准**。

- **上游仓库**：<https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing>
- **本分支的差异**：新增 iOS 交叉编译支持（`scripts/build-ios.sh`，说明见
  [docs/ios-cross-compile.md](docs/ios-cross-compile.md)）与对外 C API（`webrtc_apm_*`，
  说明见 [docs/c-api.md](docs/c-api.md)）；其余库代码保持与上游一致，便于持续跟踪上游
- **问题反馈**：库本身的问题请先到上游确认；本分支只处理 iOS 构建及本分支引入的改动
- **跟踪上游**：同步方法见 [UPDATING.md](UPDATING.md)；本地可先执行
  `git remote add upstream https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing.git`
  再拉取上游提交

> This repository is a downstream fork of the upstream
> [webrtc-audio-processing](https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing)
> project. Upstream remains the source of truth for the library code; this fork adds iOS
> cross-compilation support and a C API.

# About

This is meant to be a more Linux packaging friendly copy of the AudioProcessing
module from the [ WebRTC ](https://webrtc.googlesource.com/src) project. The
ideal case is that we make no changes to the code to make tracking upstream
code easy.

This package currently only includes the AudioProcessing bits, but I am very
open to collaborating with other projects that wish to distribute other bits of
the code and hopefully eventually have a single point of packaging all the
WebRTC code to help people reuse the code and avoid keeping private copies in
several different projects.

# Building

This project uses the [Meson build system](https://mesonbuild.com/). The
quickest way to build is:

```sh
# Initialise into the build/ directory, for a prefixed install into the
# install/ directory
meson . build -Dprefix=$PWD/install

# Run the actual build
ninja -C build

# Install locally
ninja -C build install

# The libraries, headers, and pkg-config files are now in the install/
# directory
```

# iOS cross-compilation

A standalone script builds static libraries and a ready-to-use XCFramework for
iOS devices and simulators (arm64 + x86_64):

```sh
./scripts/build-ios.sh
```

See [docs/ios-cross-compile.md](docs/ios-cross-compile.md) (Chinese) for
requirements, options, integration and limitations.

# C API

Besides the upstream C++ API, this branch ships a C ABI (`webrtc_apm_*`) for pure C,
Objective-C / Swift, Rust, Go and other external consumers:

```c
#include <modules/audio_processing/include/audio_processing_c.h>

webrtc_apm_config config;
webrtc_apm_config_init(&config);
config.echo_canceller_enabled = 1;
config.noise_suppression_enabled = 1;

webrtc_apm* apm = webrtc_apm_create(&config);

int16_t frame[480] = {0};  /* 48 kHz, mono, 10 ms */
webrtc_apm_process_stream(apm, frame, 48000, 1, frame, 1);

webrtc_apm_destroy(apm);
```

The C API lives in the same library as the C++ API, so no additional library needs to be
linked. Configuration fields, error codes, threading constraints and iOS/Swift
integration are documented in [docs/c-api.md](docs/c-api.md) (Chinese).

# Feedback

Patches, suggestions welcome. You can file an issue on our Gitlab
[repository](https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing/).

# Notes

1. It might be nice to try LTO on the library. We build a lot of code as part
   of the main AudioProcessing module deps, and it's possible that this could
   provide significant space savings.
