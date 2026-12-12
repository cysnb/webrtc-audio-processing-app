# iOS 交叉编译（备用构建）

本仓库默认只面向 Linux/macOS 打包。本文说明如何用同一份源码交叉编译出 iOS 静态库，
作为 App 端 AEC / NS / AGC 能力的备用构建；产物可直接集成进 Xcode 工程。

## 产物

```
dist/
├── WebRTCAudioProcessing.xcframework/    # 推荐直接使用
│   ├── ios-arm64/                        # 真机 arm64
│   └── ios-arm64_x86_64-simulator/       # 模拟器 universal
└── lib/
    ├── libwebrtc-audio-processing-2-device-arm64.a
    └── libwebrtc-audio-processing-2-simulator.a
```

每个切片目录下包含合并后的静态库与 `Headers/`（`absl/` + `webrtc-audio-processing-2/`）。
中间构建目录在 `build/ios/<slice>/`（已 gitignore）。

## 环境要求

- macOS + Xcode（当前验证于 Xcode 26.5 / iOS SDK 26.5）
- `python3` >= 3.10、`ninja`（`brew install ninja`）
- 首次构建需联网下载 `abseil-cpp 20240722`（wrap 依赖）
- 磁盘：约 150–250 MB（三个切片 + abseil + venv）；首次全量构建约 5–10 分钟

## 一键构建

```sh
# 真机 + 模拟器（arm64 / x86_64）
./scripts/build-ios.sh

# 只构建某一类
./scripts/build-ios.sh device
./scripts/build-ios.sh simulator

# 清理后重建
./scripts/build-ios.sh --clean

# 跳过链接冒烟测试（只产库）
./scripts/build-ios.sh --skip-verify

# 指定 deployment target 与并行度
IOS_MIN_VERSION=15.0 JOBS=6 ./scripts/build-ios.sh
```

脚本会自动：

1. 在仓库内 `.venv` 安装固定版本 `meson`（默认 1.12.1，不污染系统环境）；
2. 预取 abseil（失败时回退到 `curl` 直接写入 `subprojects/packagecache/`）；
3. 按切片生成 `build/cross/<slice>.ini`，显式指定 `-arch`、`-isysroot`、
   `-miphoneos-version-min` / `-mios-simulator-version-min`；
4. 关闭 pkg-config 与 cmake 探测，强制使用 subproject 里的 abseil，
   避免误链 Homebrew 的 host 库；
5. 用 `libtool -static` 把 webrtc 主库、内部静态库与全部 abseil 库合并成单库；
6. 用 `lipo` 合成模拟器 universal，再生成 xcframework；
7. 对每个切片做链接冒烟测试（调用 `AudioProcessingBuilder().Create()`）。

## 集成到 Xcode

### 方式一：XCFramework（推荐）

1. 把 `dist/WebRTCAudioProcessing.xcframework` 拖进工程，勾选 target；
2. `Header Search Paths` 添加两个路径（按切片，模拟器同理换成
   `ios-arm64_x86_64-simulator`）：

   ```
   $(SRCROOT)/<path>/WebRTCAudioProcessing.xcframework/ios-arm64/Headers
   $(SRCROOT)/<path>/WebRTCAudioProcessing.xcframework/ios-arm64/Headers/webrtc-audio-processing-2
   ```

   第一个用于解析 `absl/...`，第二个用于解析 `api/...`、`modules/...`。

   > 若使用 SPM `binaryTarget`，Xcode 会自动处理头文件搜索路径。

3. 代码中按上游布局 include：C++ 工程使用

   ```cpp
   #include <modules/audio_processing/include/audio_processing.h>

   rtc::scoped_refptr<webrtc::AudioProcessing> apm =
       webrtc::AudioProcessingBuilder().Create();
   ```

   C / Objective-C / Swift 工程使用本分支新增的 C API：

   ```objc
   #include <modules/audio_processing/include/audio_processing_c.h>

   webrtc_apm_config config;
   webrtc_apm_config_init(&config);
   webrtc_apm* apm = webrtc_apm_create(&config);
   ```

   C API 的完整说明见 [c-api.md](c-api.md)。

4. C++ 标准设为 C++17；`Other Linker Flags` 一般无需额外配置
   （`libc++` 由 clang++ 自动链接）。若 target 只有 ObjC/Swift 源码并通过 C API
   使用本库，链接时可能报 `std::__1::...` 未定义符号，此时需要显式加 `-lc++`。

### 方式二：直接使用 `.a`

合并后的库在 `dist/lib/`，头文件可从 xcframework 的 `Headers/`
或 `build/ios/<slice>/install/include/` 取。两者需要同时加入搜索路径：

```sh
XCF=dist/WebRTCAudioProcessing.xcframework/ios-arm64
xcrun clang++ -std=c++17 \
  -arch arm64 -isysroot "$(xcrun --sdk iphoneos --show-sdk-path)" \
  -miphoneos-version-min=13.0 \
  -I "$XCF/Headers" \
  -I "$XCF/Headers/webrtc-audio-processing-2" \
  your_app.mm \
  "$XCF/libwebrtc-audio-processing-2.a" \
  -o your_app
```

> 注意：库与头文件是两套路径——`absl/...` 在 `Headers/` 下，
> `api/...`、`modules/...` 在 `Headers/webrtc-audio-processing-2/` 下，
> 只加其中一个会报头文件找不到。

## 设计说明与限制

- **只产静态库**：iOS 上不使用动态库 / bitcode（Xcode 14 起已废弃 bitcode）；
  产物未签名，签名由宿主 App 完成。
- **abseil 已合并**：方便单文件集成。如果 App 自身也链接了 abseil，
  可能出现重复符号；此时建议不要合并 abseil，改为链接
  `build/ios/<slice>/webrtc/**/*.a` 下的分库，并让宿主使用自己的 abseil
  （脚本默认不提供该模式，需要手动调整）。
- **CoreFoundation**：abseil 的 `absl_time` 在 Apple 平台依赖 `CoreFoundation`。
  本库的 APM 代码路径不使用 `absl::Time`，正常链接无需额外 framework；
  若宿主工程报 `CFTimeZone*` / `CFAbsoluteTime*` 未定义，补 `-framework CoreFoundation`。
- **平台校验**：脚本会检查 `LC_BUILD_VERSION`，真机必须是 platform 2（IOS），
  模拟器必须是 platform 7（IOSSIMULATOR）。
- **deployment target**：默认 13.0，必须不低于当前 SDK 允许的最低值
  （SDK 26.5 为 12.0），否则脚本会直接报错。
- **模拟器切片**：`x86_64` 用于 Intel Mac；Apple Silicon 上也可交叉编译，
  但本机（Intel）未验证运行。模拟器库不能直接在 macOS 上运行。
- **示例程序**：`run-offline` 在 iOS 下只做编译链接，不参与安装；
  它需要命令行参数，无法在 App 内使用。
- **C API**：`audio_processing_c.h` 随 `Headers/` 一起安装，链接方式与 C++ API
  相同；静态库内部为 C++ 实现，纯 ObjC/Swift target 需要 `-lc++`，详见
  [c-api.md](c-api.md)。
- **多架构合并**：device 与 simulator 是不同 platform，不能 lipo 到一起，
  必须用 xcframework 区分。
- **生成物**：`build/cross/*.ini` 是脚本临时生成的，修改它不会生效；
  需要改 flag 请改脚本或通过环境变量覆盖。

## 故障排查

| 现象 | 处理 |
| --- | --- |
| `meson subprojects download` 失败 | 脚本会自动 `curl`；也可手动把 wrap 中的两个文件放进 `subprojects/packagecache/` |
| `abseil-cpp` hash 校验失败 | 删除 `subprojects/packagecache/` 与 `subprojects/abseil-cpp-*` 后重试 |
| `xcodebuild -create-xcframework` 报切片 platform 相同 | 确认 device 用 `iphoneos`、simulator 用 `iphonesimulator`，不要混用 |
| 链接报 absl 符号未定义 | 确认链接的是合并后的库；或检查是否只拷贝了 `install/lib` 下的主库 |
| 头文件找不到 | 检查 `Headers/webrtc-audio-processing-2` 是否加入搜索路径 |

## 验证

```sh
# 架构
xcrun lipo -info dist/lib/*.a

# 平台（2 = IOS，7 = IOSSIMULATOR）
xcrun otool -l dist/lib/libwebrtc-audio-processing-2-device-arm64.a \
  | sed -n 's/^ *platform //p' | sort -u

# 符号
xcrun nm -gU dist/lib/libwebrtc-audio-processing-2-device-arm64.a | c++filt \
  | grep 'AudioProcessingBuilder::Create'

# xcframework 切片
plutil -p dist/WebRTCAudioProcessing.xcframework/Info.plist
```

脚本在构建后会自动执行这些检查，并对每个切片用
`scripts/ios-link-smoke.cc` 做一次真实链接（不运行）。
