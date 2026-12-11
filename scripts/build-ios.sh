#!/usr/bin/env bash
#
# 为 webrtc-audio-processing 构建 iOS 静态库（备用构建）。
#
# 产物：
#   dist/WebRTCAudioProcessing.xcframework   device arm64 + simulator arm64/x86_64
#   dist/lib/                                合并后的单库，便于排查
#
# 用法：
#   ./scripts/build-ios.sh [all|device|simulator] [--clean] [--skip-verify] [-j N]
#
# 环境变量：
#   IOS_MIN_VERSION   deployment target，默认 13.0
#   JOBS              并行编译数，默认 CPU 核数
#   MESON_VERSION     venv 中安装的 meson 版本，默认 1.12.1
#
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

MESON_VERSION="${MESON_VERSION:-1.12.1}"
IOS_MIN_VERSION="${IOS_MIN_VERSION:-13.0}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}"

VENV="$ROOT/.venv"
MESON="$VENV/bin/meson"
BUILD_ROOT="$ROOT/build/ios"
CROSS_DIR="$ROOT/build/cross"
DIST="$ROOT/dist"
XCFRAMEWORK="$DIST/WebRTCAudioProcessing.xcframework"
SMOKE_SRC="$ROOT/scripts/ios-link-smoke.cc"
APM_NAME="webrtc-audio-processing-2"

ABSEIL_TARBALL="abseil-cpp-20240722.0.tar.gz"
ABSEIL_PATCH="abseil-cpp_20240722.0-3_patch.zip"
ABSEIL_URL="https://github.com/abseil/abseil-cpp/releases/download/20240722.0/${ABSEIL_TARBALL}"
ABSEIL_PATCH_URL="https://wrapdb.mesonbuild.com/v2/abseil-cpp_20240722.0-3/get_patch"

TARGET="all"
CLEAN=0
SKIP_VERIFY=0

log()  { printf '\033[1;34m[ios]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[ios] WARN:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[ios] ERROR:\033[0m %s\n' "$*" >&2; exit 1; }

trap 'die "脚本在第 ${LINENO} 行失败，请查看上方输出（构建日志在 build/ios/<slice>/meson-logs/）"' ERR

usage() {
  awk 'NR > 2 && /^#/ { sub(/^# ?/, ""); print; next } NR > 2 { exit }' "${BASH_SOURCE[0]}"
  exit 0
}

# ---------------------------------------------------------------------------
# 参数解析
# ---------------------------------------------------------------------------
while [[ $# -gt 0 ]]; do
  case "$1" in
    all|device|simulator) TARGET="$1" ;;
    --clean)       CLEAN=1 ;;
    --skip-verify) SKIP_VERIFY=1 ;;
    -j)            [[ $# -ge 2 ]] || die "-j 需要一个数字参数"; JOBS="$2"; shift ;;
    -h|--help)     usage ;;
    *)             die "未知参数: $1（用 --help 查看用法）" ;;
  esac
  shift
done

case "$TARGET" in
  all)       SLICES="device-arm64 sim-arm64 sim-x86_64" ;;
  device)    SLICES="device-arm64" ;;
  simulator) SLICES="sim-arm64 sim-x86_64" ;;
esac

# ---------------------------------------------------------------------------
# 切片属性
# ---------------------------------------------------------------------------
slice_sdk() {
  case "$1" in
    device-arm64) echo iphoneos ;;
    sim-arm64|sim-x86_64) echo iphonesimulator ;;
  esac
}

slice_arch() {
  case "$1" in
    device-arm64|sim-arm64) echo arm64 ;;
    sim-x86_64) echo x86_64 ;;
  esac
}

# 模拟器与真机使用不同的 deployment target flag
slice_min_flag() {
  case "$1" in
    device-arm64) echo -miphoneos-version-min ;;
    *)            echo -mios-simulator-version-min ;;
  esac
}

# Meson 的 cpu_family 命名
slice_cpu_family() {
  case "$(slice_arch "$1")" in
    arm64)  echo aarch64 ;;
    x86_64) echo x86_64 ;;
  esac
}

slice_builddir() { echo "$BUILD_ROOT/$1"; }

# ---------------------------------------------------------------------------
# 前置检查
# ---------------------------------------------------------------------------
check_host() {
  [[ "$(uname -s)" == Darwin ]] || die "仅支持 macOS"

  command -v xcrun     >/dev/null || die "找不到 xcrun，请安装 Xcode"
  command -v xcodebuild >/dev/null || die "找不到 xcodebuild，请安装 Xcode"
  command -v ninja     >/dev/null || die "找不到 ninja（brew install ninja）"
  command -v python3   >/dev/null || die "找不到 python3"

  python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)' \
    || die "meson 需要 Python >= 3.10，当前为 $(python3 --version)"

  local sdk_path min_sdk
  sdk_path="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null)" \
    || die "找不到 iphoneos SDK，请运行 xcodebuild -downloadPlatform iOS 或更新 Xcode"
  [[ -d "$sdk_path" ]] || die "iphoneos SDK 路径不存在: $sdk_path"

  min_sdk="$(plutil -extract MinimumDeploymentTarget raw "$sdk_path/SDKSettings.plist" 2>/dev/null || echo 0)"
  python3 -c '
import sys
def v(s):
    return tuple(int(x) for x in s.split("."))
sys.exit(0 if v(sys.argv[1]) >= v(sys.argv[2]) else 1)
' "$IOS_MIN_VERSION" "$min_sdk" \
    || die "IOS_MIN_VERSION=$IOS_MIN_VERSION 低于当前 SDK 允许的最低版本 $min_sdk"

  log "Xcode: $(xcodebuild -version 2>/dev/null | sed -n 1p)"
  log "iOS SDK: $(xcrun --sdk iphoneos --show-sdk-version)，deployment target: $IOS_MIN_VERSION"
  log "并行任务数: $JOBS"
}

# ---------------------------------------------------------------------------
# meson 环境
# ---------------------------------------------------------------------------
ensure_meson() {
  if [[ -x "$MESON" ]] && "$MESON" --version >/dev/null 2>&1; then
    return
  fi
  log "创建 venv 并安装 meson==$MESON_VERSION"
  python3 -m venv "$VENV"
  PIP_CACHE_DIR="$ROOT/.cache/pip" "$VENV/bin/pip" install --quiet --upgrade pip
  PIP_CACHE_DIR="$ROOT/.cache/pip" "$VENV/bin/pip" install --quiet "meson==$MESON_VERSION"
  "$MESON" --version >/dev/null || die "meson 安装失败"
  log "meson $("$MESON" --version) 就绪"
}

# 预取 abseil（wrap 需要联网；失败则手动放进 packagecache，meson 会校验 hash）
prefetch_wraps() {
  log "预取 subprojects（abseil-cpp 20240722）"
  if "$MESON" subprojects download >/dev/null 2>&1; then
    return
  fi
  warn "meson subprojects download 失败，尝试用 curl 直接下载到 packagecache"
  local cache="$ROOT/subprojects/packagecache"
  mkdir -p "$cache"
  curl -fL --retry 3 --connect-timeout 20 \
    -o "$cache/$ABSEIL_TARBALL" "$ABSEIL_URL" \
    || die "下载 abseil 源码失败（可手动放到 $cache/$ABSEIL_TARBALL）"
  curl -fL --retry 3 --connect-timeout 20 \
    -o "$cache/$ABSEIL_PATCH" "$ABSEIL_PATCH_URL" \
    || die "下载 abseil wrapdb patch 失败（可手动放到 $cache/$ABSEIL_PATCH）"
}

# ---------------------------------------------------------------------------
# 生成 cross file
# ---------------------------------------------------------------------------
write_cross_file() {
  local slice="$1"
  local sdk arch minflag sdk_path cc cxx ar ranlib strip
  sdk="$(slice_sdk "$slice")"
  arch="$(slice_arch "$slice")"
  minflag="$(slice_min_flag "$slice")"

  sdk_path="$(xcrun --sdk "$sdk" --show-sdk-path)" \
    || die "找不到 $sdk SDK"
  cc="$(xcrun --find --sdk "$sdk" clang)"
  cxx="$(xcrun --find --sdk "$sdk" clang++)"
  ar="$(xcrun --find --sdk "$sdk" ar)"
  ranlib="$(xcrun --find --sdk "$sdk" ranlib)"
  strip="$(xcrun --find --sdk "$sdk" strip)"

  mkdir -p "$CROSS_DIR"
  local out="$CROSS_DIR/$slice.ini"
  local flags="-arch $arch -isysroot $sdk_path $minflag=$IOS_MIN_VERSION"
  # 生成带完整路径的 cross file，避免依赖调用方环境
  cat > "$out" <<EOF
[host_machine]
system = 'darwin'
cpu_family = '$(slice_cpu_family "$slice")'
cpu = '$(slice_cpu_family "$slice")'
endian = 'little'

[properties]
needs_exe_wrapper = true

[built-in options]
c_args = ['-arch', '$arch', '-isysroot', '$sdk_path', '$minflag=$IOS_MIN_VERSION']
cpp_args = ['-arch', '$arch', '-isysroot', '$sdk_path', '$minflag=$IOS_MIN_VERSION']
c_link_args = ['-arch', '$arch', '-isysroot', '$sdk_path', '$minflag=$IOS_MIN_VERSION']
cpp_link_args = ['-arch', '$arch', '-isysroot', '$sdk_path', '$minflag=$IOS_MIN_VERSION']

[binaries]
c = '$cc'
cpp = '$cxx'
ar = '$ar'
ranlib = '$ranlib'
strip = '$strip'
pkg-config = 'false'
cmake = 'false'
EOF
  log "cross file: $out ($flags)"
}

# ---------------------------------------------------------------------------
# 构建单个切片
# ---------------------------------------------------------------------------
build_slice() {
  local slice="$1"
  local builddir
  builddir="$(slice_builddir "$slice")"

  write_cross_file "$slice"

  log "==> 配置 $slice"
  local -a setup_args=(setup "$builddir")
  if [[ -f "$builddir/build.ninja" ]]; then
    setup_args+=(--reconfigure)
  fi
  # pkg-config / cmake 已在 cross file 中禁用；forcefallback 确保用 subproject 的 abseil
  PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR= \
  "$MESON" "${setup_args[@]}" \
    --cross-file "$CROSS_DIR/$slice.ini" \
    --default-library=static \
    --buildtype=release \
    --prefix "$builddir/install" \
    --wrap-mode=forcefallback \
    -Dneon=auto \
    -Dinline-sse=true

  log "==> 编译 $slice"
  "$MESON" compile -C "$builddir" -j "$JOBS"

  log "==> 安装 $slice"
  "$MESON" install -C "$builddir" --no-rebuild --quiet
}

# ---------------------------------------------------------------------------
# 合并静态库：webrtc 主库 + 内部库 + abseil
# ---------------------------------------------------------------------------
merge_slice() {
  local slice="$1"
  local builddir prefix mainlib main_in_build
  builddir="$(slice_builddir "$slice")"
  prefix="$builddir/install"

  mainlib="$prefix/lib/lib$APM_NAME.a"
  [[ -f "$mainlib" ]] || die "$slice 未生成主库: $mainlib"

  main_in_build="$(find "$builddir" -name "lib$APM_NAME.a" -not -path "$builddir/install/*" | sed -n 1p)"
  [[ -n "$main_in_build" ]] || die "$slice 构建树中找不到主库"

  # 主库放最前，其余依次追加（libtool 合并后由链接器做 archive 内部符号解析）
  local -a archives=("$main_in_build")
  while IFS= read -r lib; do
    if [[ "$lib" == "$main_in_build" ]]; then
      continue
    fi
    archives+=("$lib")
  done < <(find "$builddir" -name '*.a' \
             -not -path "$builddir/install/*" \
             -not -path "$builddir/examples/*" | sort)

  log "==> 合并 ${slice}：${#archives[@]} 个静态库 -> $mainlib"
  xcrun libtool -static -no_warning_for_no_symbols -o "$mainlib.tmp" "${archives[@]}" >/dev/null
  mv "$mainlib.tmp" "$mainlib"
  log "    $(du -h "$mainlib" | cut -f1)  $mainlib"
}

# ---------------------------------------------------------------------------
# 校验
# ---------------------------------------------------------------------------
verify_slice() {
  local slice="$1"
  local builddir prefix lib arch sdk sdk_path minflag platforms
  builddir="$(slice_builddir "$slice")"
  prefix="$builddir/install"
  lib="$prefix/lib/lib$APM_NAME.a"
  arch="$(slice_arch "$slice")"
  sdk="$(slice_sdk "$slice")"
  minflag="$(slice_min_flag "$slice")"
  sdk_path="$(xcrun --sdk "$sdk" --show-sdk-path)"

  local info
  info="$(xcrun lipo -info "$lib")" || die "$slice lipo 失败"
  log "==> 校验 ${slice}：$info"
  echo "$info" | grep -q "$arch" || die "$slice 缺少 $arch 架构"

  # 静态库成员由同一编译器产出，取第一个成员检查 platform / minos
  local platform_name expected_platform
  platforms="$(xcrun otool -l "$lib" | sed -n 's/^ *platform //p' | sort -u | tr '\n' ' ')"
  case "$(echo "$platforms" | tr -d ' ')" in
    2) platform_name=IOS ;;
    7) platform_name=IOSSIMULATOR ;;
    *) platform_name="unknown($platforms)" ;;
  esac
  case "$slice" in
    device-*) expected_platform=IOS ;;
    *)        expected_platform=IOSSIMULATOR ;;
  esac
  log "    LC_BUILD_VERSION platform: $platform_name"
  [[ "$platform_name" == "$expected_platform" ]] \
    || die "$slice platform 应为 $expected_platform，实际为 $platform_name"

  # 链接冒烟测试（只链接，不运行）
  if [[ "$SKIP_VERIFY" -eq 0 ]]; then
    log "==> 链接冒烟测试 $slice"
    xcrun --sdk "$sdk" clang++ \
      -std=c++17 -arch "$arch" -isysroot "$sdk_path" "$minflag=$IOS_MIN_VERSION" \
      -I"$prefix/include/webrtc-audio-processing-2" \
      -I"$prefix/include" \
      "$SMOKE_SRC" \
      -L"$prefix/lib" -l"$APM_NAME" \
      -o "$builddir/ios-link-smoke"
    log "    链接通过: $builddir/ios-link-smoke"
  fi
}

verify_xcframework() {
  local plist="$XCFRAMEWORK/Info.plist"
  [[ -f "$plist" ]] || die "xcframework 缺少 Info.plist"
  log "==> xcframework 切片："
  plutil -p "$plist" | sed -n 's/.*LibraryIdentifier" => "\(.*\)"/    \1/p'
}

# ---------------------------------------------------------------------------
# 打包
# ---------------------------------------------------------------------------
package() {
  local dev_lib sim_universal
  dev_lib="$(slice_builddir device-arm64)/install/lib/lib$APM_NAME.a"
  mkdir -p "$DIST/lib"

  if [[ -f "$dev_lib" ]]; then
    cp "$dev_lib" "$DIST/lib/lib$APM_NAME-device-arm64.a"
  fi

  if [[ -f "$(slice_builddir sim-arm64)/install/lib/lib$APM_NAME.a" && \
        -f "$(slice_builddir sim-x86_64)/install/lib/lib$APM_NAME.a" ]]; then
    log "==> 合并模拟器 universal 库"
    sim_universal="$DIST/lib/lib$APM_NAME-simulator.a"
    xcrun lipo -create \
      "$(slice_builddir sim-arm64)/install/lib/lib$APM_NAME.a" \
      "$(slice_builddir sim-x86_64)/install/lib/lib$APM_NAME.a" \
      -output "$sim_universal"
    xcrun lipo -info "$sim_universal"
  fi

  # 只有 device 与两个模拟器切片都齐备时才生成 xcframework
  if [[ -f "$dev_lib" && -f "$DIST/lib/lib$APM_NAME-simulator.a" ]]; then
    log "==> 生成 xcframework"
    # 两个切片用相同库名，避免 xcframework 内文件名带 -device-arm64 后缀
    local staging="$DIST/.xcframework-staging"
    rm -rf "$staging"
    mkdir -p "$staging/device" "$staging/sim"
    cp "$DIST/lib/lib$APM_NAME-device-arm64.a" "$staging/device/lib$APM_NAME.a"
    cp "$DIST/lib/lib$APM_NAME-simulator.a"    "$staging/sim/lib$APM_NAME.a"
    rm -rf "$XCFRAMEWORK"
    xcodebuild -create-xcframework \
      -library "$staging/device/lib$APM_NAME.a" \
      -headers "$(slice_builddir device-arm64)/install/include" \
      -library "$staging/sim/lib$APM_NAME.a" \
      -headers "$(slice_builddir sim-arm64)/install/include" \
      -output "$XCFRAMEWORK" >/dev/null
    rm -rf "$staging"
  else
    warn "切片不全，跳过 xcframework（先构建 all）"
  fi
}

# ---------------------------------------------------------------------------
# main
# ---------------------------------------------------------------------------
main() {
  check_host
  ensure_meson

  if [[ "$CLEAN" -eq 1 ]]; then
    log "清理 build/ios、build/cross、dist"
    rm -rf "${BUILD_ROOT:?}" "${CROSS_DIR:?}" "${DIST:?}"
  fi

  prefetch_wraps

  local slice
  for slice in $SLICES; do
    build_slice "$slice"
    merge_slice "$slice"
    verify_slice "$slice"
  done

  package

  if [[ -f "$XCFRAMEWORK/Info.plist" ]]; then
    verify_xcframework
    log "完成：$XCFRAMEWORK ($(du -sh "$XCFRAMEWORK" | cut -f1))"
  fi

  log "其他产物："
  find "$DIST" -maxdepth 2 | sort | sed 's/^/    /'
}

main "$@"
