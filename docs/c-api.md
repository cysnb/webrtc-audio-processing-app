# C API 使用说明（本分支新增）

本分支在原有 C++ API 之外新增了一套 **C ABI**（符号前缀 `webrtc_apm_`），
供纯 C、Objective-C / Swift、Rust、Go 等外部工程直接调用 APM 的回声消除、
噪声抑制、AGC、高通滤波与统计能力，不需要接触 C++ 模板、`rtc::scoped_refptr`
或 abseil 头文件。

> 该 C API 是本仓库（`webrtc-audio-processing` 下游 fork）新增的内容，不属于
> 上游 WebRTC。C++ API 与上游保持一致，两者可以混用。

## 1. 头文件与安装位置

- 源码：`webrtc/modules/audio_processing/include/audio_processing_c.h`
- 安装后（Linux/macOS）：

  ```
  $includedir/webrtc-audio-processing-2/modules/audio_processing/include/audio_processing_c.h
  ```

- iOS xcframework 中：

  ```
  WebRTCAudioProcessing.xcframework/<slice>/Headers/webrtc-audio-processing-2/modules/audio_processing/include/audio_processing_c.h
  ```

调用方统一这样包含（与现有 C++ 头文件的路径风格一致）：

```c
#include <modules/audio_processing/include/audio_processing_c.h>
```

头文件只依赖 C 标准库（`stddef.h`、`stdint.h`）和已随包安装的
`rtc_base/system/rtc_export.h`，在 C11 与 C++17 下都可以直接包含。

## 2. 生命周期

```c
webrtc_apm_config config;
webrtc_apm_config_init(&config);          /* 先取默认配置 */
config.echo_canceller_enabled = 1;        /* 再按需修改 */

webrtc_apm* apm = webrtc_apm_create(&config);  /* NULL 表示使用默认配置 */
if (apm == NULL) {
  /* 创建失败（通常为内存不足） */
}

/* ... 处理音频 ... */

webrtc_apm_destroy(apm);
```

- 句柄是不透明类型，内部持有 `webrtc::AudioProcessing` 的引用计数；
  `webrtc_apm_destroy()` 释放引用。`destroy(NULL)` 是安全的 no-op。
- 库内部没有全局状态，多个句柄可以互不影响地并存。
- `webrtc_apm_create(NULL)` 等价于“使用 APM 默认配置”：所有组件默认关闭。
- `webrtc_apm_apply_config()` 可在运行期更新配置；它会立即生效，但可能重置
  部分子模块，建议只在初始化阶段调用。运行期调整增益优先使用
  `webrtc_apm_set_capture_pre_gain()` / `webrtc_apm_set_compression_gain_db()`。

## 3. 最小示例

```c
#include <stdint.h>
#include <modules/audio_processing/include/audio_processing_c.h>

int main(void) {
  webrtc_apm_config config;
  webrtc_apm_config_init(&config);
  config.echo_canceller_enabled = 1;
  config.noise_suppression_enabled = 1;
  config.noise_suppression_level = WEBRTC_APM_NS_LEVEL_HIGH;
  config.high_pass_filter_enabled = 1;
  config.gain_controller2_enabled = 1;

  webrtc_apm* apm = webrtc_apm_create(&config);
  if (apm == NULL) {
    return 1;
  }

  /* 48 kHz、单声道、10 ms = 480 个样本 */
  int16_t frame[480] = {0};
  if (webrtc_apm_process_stream(apm, frame, 48000, 1, frame, 1) !=
      WEBRTC_APM_ERROR_NONE) {
    webrtc_apm_destroy(apm);
    return 2;
  }

  webrtc_apm_destroy(apm);
  return 0;
}
```

完整可编译的示例见 `examples/run-offline-c.c`（构建目标 `run-offline-c`）。

## 4. 典型实时处理循环

APM 以约 10 ms 为一帧处理。int16 输入是**交错**布局；float 输入是**分声道**
指针数组，样本范围 `[-1, 1]`。

```c
const int sample_rate = 48000;
const int frame_samples = webrtc_apm_frame_size(sample_rate); /* 480 */

/* 每帧：先处理 render（远端参考），再处理 capture（近端麦克风）。 */
webrtc_apm_set_stream_delay_ms(apm, delay_ms);   /* 启用 AEC 时必须设置 */

/* AGC1 的 ADAPTIVE_ANALOG 模式要求每帧传入当前模拟电平 [0, 255]。 */
webrtc_apm_set_stream_analog_level(apm, current_analog_level);

/* render 帧，通常不需要输出，可以原地处理 */
webrtc_apm_process_reverse_stream(apm, render_frame, sample_rate, 1,
                                  render_frame, 1);

/* capture 帧 */
webrtc_apm_process_stream(apm, capture_frame, sample_rate, 1,
                          capture_frame, 1);

/* 把推荐电平应用到音频硬件 */
int recommended_level = 0;
webrtc_apm_get_recommended_stream_analog_level(apm, &recommended_level);

/* 输出被静音时可以告知 APM（可选） */
webrtc_apm_set_output_will_be_muted(apm, output_muted);
```

要点：

- 每声道输入/输出样本数必须恰好等于 `webrtc_apm_frame_size(sample_rate)`；
  APM 不做任意长度切分。
- `src` 与 `dest` 可以指向同一块内存（原地处理）。
- `output_channels` 必须是 `1` 或者等于 `input_channels`；多声道输入配单声道
  输出时执行降混。
- 采样率在输入与输出之间必须一致；需要重采样时请调用方自行处理。
- float 版本示例：

  ```c
  /* 分声道指针数组，每声道 frame_samples 个 float */
  webrtc_apm_process_stream_float(apm, (const float* const*)in_planes,
                                  sample_rate, channels,
                                  out_planes, channels);
  ```

- 只需要更新 render 参考信号分析、不产生输出时，可用
  `webrtc_apm_analyze_reverse_stream_float()`。

## 5. 配置字段

字段与 `webrtc::AudioProcessing::Config` 的非废弃字段一一对应；bool 一律用
`int`（0/1）。默认值由 `webrtc_apm_config_init()` 写入，**不要用 `{0}` 或
`memset` 当默认配置**（部分默认值非 0）。

### 5.1 Pipeline

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `maximum_internal_processing_rate` | `pipeline.maximum_internal_processing_rate` | 48000（仅 32000/48000 有效） |
| `multi_channel_render` | `pipeline.multi_channel_render` | 0 |
| `multi_channel_capture` | `pipeline.multi_channel_capture` | 0 |
| `capture_downmix_method` | `pipeline.capture_downmix_method` | `WEBRTC_APM_DOWNMIX_AVERAGE_CHANNELS` |

### 5.2 前置放大与电平调整

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `pre_amplifier_enabled` | `pre_amplifier.enabled` | 0 |
| `pre_amplifier_fixed_gain_factor` | `pre_amplifier.fixed_gain_factor` | 1.0 |
| `capture_level_adjustment_enabled` | `capture_level_adjustment.enabled` | 0 |
| `capture_level_adjustment_pre_gain_factor` | `capture_level_adjustment.pre_gain_factor` | 1.0 |
| `capture_level_adjustment_post_gain_factor` | `capture_level_adjustment.post_gain_factor` | 1.0 |
| `analog_mic_gain_emulation_enabled` | `capture_level_adjustment.analog_mic_gain_emulation.enabled` | 0 |
| `analog_mic_gain_emulation_initial_level` | `...analog_mic_gain_emulation.initial_level` | 255 |

### 5.3 高通滤波、回声消除与噪声抑制

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `high_pass_filter_enabled` | `high_pass_filter.enabled` | 0 |
| `high_pass_filter_apply_in_full_band` | `high_pass_filter.apply_in_full_band` | 1 |
| `echo_canceller_enabled` | `echo_canceller.enabled` | 0 |
| `echo_canceller_mobile_mode` | `echo_canceller.mobile_mode` | 0 |
| `echo_canceller_export_linear_aec_output` | `echo_canceller.export_linear_aec_output` | 0 |
| `echo_canceller_enforce_high_pass_filtering` | `echo_canceller.enforce_high_pass_filtering` | 1 |
| `noise_suppression_enabled` | `noise_suppression.enabled` | 0 |
| `noise_suppression_level` | `noise_suppression.level` | 1（`MODERATE`） |
| `noise_suppression_analyze_linear_aec_output_when_available` | `noise_suppression.analyze_linear_aec_output_when_available` | 0 |

### 5.4 AGC1

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `gain_controller1_enabled` | `gain_controller1.enabled` | 0 |
| `gain_controller1_mode` | `gain_controller1.mode` | 0（`ADAPTIVE_ANALOG`） |
| `gain_controller1_target_level_dbfs` | `gain_controller1.target_level_dbfs` | 3 |
| `gain_controller1_compression_gain_db` | `gain_controller1.compression_gain_db` | 9 |
| `gain_controller1_enable_limiter` | `gain_controller1.enable_limiter` | 1 |
| `gain_controller1_analog_gain_controller_enabled` | `...analog_gain_controller.enabled` | 1 |
| `gain_controller1_clipped_level_min` | `...clipped_level_min` | 70 |
| `gain_controller1_enable_digital_adaptive` | `...enable_digital_adaptive` | 1 |
| `gain_controller1_clipped_level_step` | `...clipped_level_step` | 15 |
| `gain_controller1_clipped_ratio_threshold` | `...clipped_ratio_threshold` | 0.1 |
| `gain_controller1_clipped_wait_frames` | `...clipped_wait_frames` | 300 |

### 5.5 AGC1 削波预测器

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `clipping_predictor_enabled` | `...clipping_predictor.enabled` | 0 |
| `clipping_predictor_mode` | `...clipping_predictor.mode` | 0（`CLIPPING_EVENT_PREDICTION`） |
| `clipping_predictor_window_length` | `...window_length` | 5 |
| `clipping_predictor_reference_window_length` | `...reference_window_length` | 5 |
| `clipping_predictor_reference_window_delay` | `...reference_window_delay` | 5 |
| `clipping_predictor_clipping_threshold` | `...clipping_threshold` | -1.0 |
| `clipping_predictor_crest_factor_margin` | `...crest_factor_margin` | 3.0 |
| `clipping_predictor_use_predicted_step` | `...use_predicted_step` | 1 |

### 5.6 AGC2

| C 字段 | C++ 对应 | 默认值 |
| --- | --- | --- |
| `gain_controller2_enabled` | `gain_controller2.enabled` | 0 |
| `gain_controller2_input_volume_controller_enabled` | `gain_controller2.input_volume_controller.enabled` | 0 |
| `gain_controller2_adaptive_digital_enabled` | `gain_controller2.adaptive_digital.enabled` | 0 |
| `gain_controller2_adaptive_digital_headroom_db` | `...adaptive_digital.headroom_db` | 5.0 |
| `gain_controller2_adaptive_digital_max_gain_db` | `...max_gain_db` | 50.0 |
| `gain_controller2_adaptive_digital_initial_gain_db` | `...initial_gain_db` | 15.0 |
| `gain_controller2_adaptive_digital_max_gain_change_db_per_second` | `...max_gain_change_db_per_second` | 6.0 |
| `gain_controller2_adaptive_digital_max_output_noise_level_dbfs` | `...max_output_noise_level_dbfs` | -50.0 |
| `gain_controller2_fixed_digital_gain_db` | `gain_controller2.fixed_digital.gain_db` | 0.0 |

> 已废弃的 `transient_suppression` 与 `gain_controller1.analog_gain_controller.startup_min_volume`
> 不在 C 配置中暴露。

## 6. 枚举

| 枚举 | 取值 |
| --- | --- |
| `webrtc_apm_capture_downmix_method` | `WEBRTC_APM_DOWNMIX_AVERAGE_CHANNELS`(0), `WEBRTC_APM_DOWNMIX_USE_FIRST_CHANNEL`(1) |
| `webrtc_apm_noise_suppression_level` | `LOW`(0), `MODERATE`(1), `HIGH`(2), `VERY_HIGH`(3) |
| `webrtc_apm_gain_controller1_mode` | `ADAPTIVE_ANALOG`(0), `ADAPTIVE_DIGITAL`(1), `FIXED_DIGITAL`(2) |
| `webrtc_apm_clipping_predictor_mode` | `CLIPPING_EVENT_PREDICTION`(0), `ADAPTIVE_STEP_CLIPPING_PEAK_PREDICTION`(1), `FIXED_STEP_CLIPPING_PEAK_PREDICTION`(2) |

配置文件中的枚举字段类型是 `int`，直接赋上面这些常量即可。实现里会做防御性
clamp，非法值按最近的合法值处理。

## 7. 错误码

函数返回 `int`：`0` 成功，负数为错误。数值与 C++ 的
`webrtc::AudioProcessing::Error` 对齐，可用 `webrtc_apm_error_to_string()`
转成可读字符串。

| 常量 | 值 | 含义 |
| --- | --- | --- |
| `WEBRTC_APM_ERROR_NONE` | 0 | 成功 |
| `WEBRTC_APM_ERROR_UNSPECIFIED` | -1 | 未指定错误 |
| `WEBRTC_APM_ERROR_CREATION_FAILED` | -2 | 创建失败 |
| `WEBRTC_APM_ERROR_UNSUPPORTED_COMPONENT` | -3 | 不支持的组件 |
| `WEBRTC_APM_ERROR_UNSUPPORTED_FUNCTION` | -4 | 不支持的功能 |
| `WEBRTC_APM_ERROR_NULL_POINTER` | -5 | 空指针参数 |
| `WEBRTC_APM_ERROR_BAD_PARAMETER` | -6 | 参数非法 |
| `WEBRTC_APM_ERROR_BAD_SAMPLE_RATE` | -7 | 采样率非法 |
| `WEBRTC_APM_ERROR_BAD_DATA_LENGTH` | -8 | 数据长度非法 |
| `WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS` | -9 | 声道数非法 |
| `WEBRTC_APM_ERROR_FILE` | -10 | 文件错误 |
| `WEBRTC_APM_ERROR_STREAM_PARAMETER_NOT_SET` | -11 | 流参数未设置 |
| `WEBRTC_APM_ERROR_NOT_ENABLED` | -12 | 功能未启用 |
| `WEBRTC_APM_ERROR_BAD_STREAM_PARAMETER_WARNING` | -13 | warning：参数越界，处理继续 |

## 8. 统计信息

```c
webrtc_apm_statistics stats;
if (webrtc_apm_get_statistics(apm, 0 /* has_remote_tracks */, &stats) ==
    WEBRTC_APM_ERROR_NONE) {
  if (stats.has_residual_echo_likelihood) {
    /* stats.residual_echo_likelihood ... */
  }
}
```

`has_remote_tracks` 非 0 表示当前存在远端音轨（通常处于通话中）。输出结构会
先清零，只有实际可用的字段才把对应 `has_*` 置 1。字段含义与 C++
`AudioProcessingStats` 一致。

当前基线（WebRTC M131）下各字段的实际可用性：

| 字段 | 可用性 | 条件 / 说明 |
| --- | --- | --- |
| `echo_return_loss` | 可能非零 | 启用 `echo_canceller` 且非 `mobile_mode`，并输入 render 参考 |
| `echo_return_loss_enhancement` | 可能非零 | 同上 |
| `delay_ms` | 可能非零 | 同上 |
| `voice_detected` | 恒为 0 | 上游已移除内置 VAD，不再上报该统计 |
| `divergent_filter_fraction` | 恒为 0 | 底层已无赋值来源 |
| `delay_median_ms` | 恒为 0 | 底层已无赋值来源 |
| `delay_standard_deviation_ms` | 恒为 0 | 底层已无赋值来源 |
| `residual_echo_likelihood` | 恒为 0 | C API 未注入 `EchoDetector` |
| `residual_echo_likelihood_recent_max` | 恒为 0 | 同上 |

`has_remote_tracks` 目前不影响返回内容（C++ 侧直接忽略该参数）。

> RMS / SNR / 语音活动检测不在 APM 的 C API 能力范围内：APM 内部虽有电平与
> VAD 相关实现（如 `RmsLevel`、AGC1 的 `Agc`），但没有公开出口。需要这些指标
> 时，请从 `process_stream` 的输入或输出 PCM 自行计算。

## 9. 采样率与帧长

| 接口 | 采样率 | 说明 |
| --- | --- | --- |
| int16 | 8000 / 16000 / 32000 / 48000 | native rate，输入/输出采样率必须相同 |
| float | 8000 – 384000 | 输入/输出采样率必须相同；支持任意 rate |

每声道帧长固定为 `webrtc_apm_frame_size(sample_rate)`，即
`sample_rate / 100`。采样率不是 100 的整数倍时（如 44100、22050），帧长按
向下取整，APM 内部会做重采样，音质略受影响。

## 10. 线程与实时约束

C API 不额外加锁，语义完全沿用 APM：

1. `webrtc_apm_process_stream*()` / `webrtc_apm_process_reverse_stream*()` /
   `webrtc_apm_analyze_reverse_stream_float()` 不能并发调用同一个句柄；
2. 流参数 setter（`set_stream_delay_ms`、`set_stream_analog_level`、
   `set_stream_key_pressed`、`set_output_will_be_muted`）不得与处理函数并发；
3. 参数 getter 不得与对应 setter 并发；
4. `webrtc_apm_apply_config()` / `webrtc_apm_initialize()` 应在没有处理时调用。

`webrtc_apm_config_init()` 与 `webrtc_apm_error_to_string()` 无状态，可任意
线程调用。

## 11. 与 C++ API 的差异（未暴露的能力）

C API 覆盖核心处理路径，以下 C++ 能力未暴露；如需使用请直接使用 C++ API：

- `AudioProcessing::Initialize(const ProcessingConfig&)`：C API 由处理函数
  自动推断格式；
- AecDump（`CreateAndAttachAecDump` / `AttachAecDump` / `DetachAecDump`）；
- 自定义子模块注入：`CustomProcessing`、`CustomAudioAnalyzer`、
  `EchoControlFactory`、`EchoDetector`；
- `GetConfig()`；
- `GetLinearAecOutput()`；
- `RuntimeSetting` 的其他类型（playout volume/device change、custom render
  setting、capture post gain、capture output used 等）；
- `proc_sample_rate_hz()` 等内部 getter；
- 已废弃的 `TransientSuppression` 配置。

## 12. 链接与集成

C API 的符号与 C++ API 在**同一个库**里（`libwebrtc-audio-processing-2`），
不需要额外链接第二个库。

### 12.1 Linux / macOS（pkg-config）

```sh
cc -std=c11 app.c \
   $(pkg-config --cflags --libs webrtc-audio-processing-2) \
   -o app
```

库内部是 C++ 实现：

- 链接**共享库**时，C++ 运行时已由共享库依赖，通常无需手动加；
- 链接**静态库**时，必须额外链接 C++ 运行时：macOS/clang 用 `-lc++`，
  Linux/GCC 用 `-lstdc++`；
- 也可以直接用 `clang++` / `g++` 链接 C 目标文件，由 C++ 驱动自动处理。

### 12.2 iOS（xcframework）

1. 把 `dist/WebRTCAudioProcessing.xcframework` 加入工程；
2. `Header Search Paths` 加入（按切片）：

   ```
   $(SRCROOT)/<path>/WebRTCAudioProcessing.xcframework/ios-arm64/Headers
   $(SRCROOT)/<path>/WebRTCAudioProcessing.xcframework/ios-arm64/Headers/webrtc-audio-processing-2
   ```

3. 代码中 include：

   ```objc
   #include <modules/audio_processing/include/audio_processing_c.h>
   ```

4. 静态库内部依赖 C++ 运行时。纯 ObjC/Swift target 若报
   `std::__1::...` 未定义符号，在 `Other Linker Flags` 增加 `-lc++`。
5. Swift 通过 Objective-C bridging header 导入该头文件后，`webrtc_apm`
   会以 `OpaquePointer` 形式出现，直接传给各 `webrtc_apm_*` 函数即可。

### 12.3 Windows

头文件使用 `RTC_EXPORT`，库以 DLL 形式导出/导入；使用预编译库时请与库的
导出一致地设置 `WEBRTC_LIBRARY_IMPL` 等宏（pkg-config 已包含所需 cflags）。

## 13. ABI 兼容性

- 新增 C API 是纯增量改动，不改变现有 C++ API 和已安装头文件；
- C 结构体只会在**尾部追加**字段；结构体大小变化时调用方需要重新编译；
- 错误码数值、枚举数值与现有 C++ 定义保持同步（源码中有 `static_assert`
  校验）；
- 句柄是不透明类型，内部布局不属于 ABI。

## 14. 故障排查

| 现象 | 处理 |
| --- | --- |
| `webrtc_apm_create()` 返回 NULL | 检查内存；配置本身不会导致创建失败 |
| 处理返回 `-7` | 采样率非法；int16 只用 native rate |
| 处理返回 `-9` | 声道数非法，或 `output_channels` 既不是 1 也不等于输入声道数 |
| 处理返回 `-6` | 压缩增益越界（`set_compression_gain_db` 仅接受 0..90） |
| 链接报 C++ 符号未定义 | 静态链接时补 `-lc++`（Apple）或 `-lstdc++`（Linux） |
| iOS 报头文件找不到 | 同时加 `Headers` 与 `Headers/webrtc-audio-processing-2` 两个搜索路径 |
| 回声消除效果差 | 确认每帧调用了 `set_stream_delay_ms()`，并正确区分 render/capture |
