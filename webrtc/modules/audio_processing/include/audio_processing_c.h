/*
 *  Copyright (c) 2026 The webrtc-audio-processing authors. All Rights Reserved.
 *
 *  本文件是 webrtc-audio-processing 下游 fork 新增的 C API，不属于上游 WebRTC
 *  代码。许可证与仓库其他文件一致，见根目录 COPYING。
 *
 *  该头文件只依赖 C 标准库，可被纯 C（C11）或 C++ 工程包含。内部实现仍然是
 *  WebRTC 的 C++ AudioProcessing，因此 C 调用方在链接时需要链接 C++ 运行时。
 */

#ifndef MODULES_AUDIO_PROCESSING_INCLUDE_AUDIO_PROCESSING_C_H_
#define MODULES_AUDIO_PROCESSING_INCLUDE_AUDIO_PROCESSING_C_H_

#include <stddef.h>
#include <stdint.h>

#include "rtc_base/system/rtc_export.h"

#ifdef __cplusplus
extern "C" {
#endif

// 不透明句柄。每个句柄对应一个独立的 AudioProcessing 实例，句柄之间互不影响，
// 库内部不使用全局状态。
typedef struct webrtc_apm webrtc_apm;

// 错误码。数值与 C++ 侧 webrtc::AudioProcessing::Error 保持一致：
// 0 表示成功；负数为错误；-13 是 warning，处理会继续，参数可能被截断。
typedef enum webrtc_apm_error {
  WEBRTC_APM_ERROR_NONE = 0,
  WEBRTC_APM_ERROR_UNSPECIFIED = -1,
  WEBRTC_APM_ERROR_CREATION_FAILED = -2,
  WEBRTC_APM_ERROR_UNSUPPORTED_COMPONENT = -3,
  WEBRTC_APM_ERROR_UNSUPPORTED_FUNCTION = -4,
  WEBRTC_APM_ERROR_NULL_POINTER = -5,
  WEBRTC_APM_ERROR_BAD_PARAMETER = -6,
  WEBRTC_APM_ERROR_BAD_SAMPLE_RATE = -7,
  WEBRTC_APM_ERROR_BAD_DATA_LENGTH = -8,
  WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS = -9,
  WEBRTC_APM_ERROR_FILE = -10,
  WEBRTC_APM_ERROR_STREAM_PARAMETER_NOT_SET = -11,
  WEBRTC_APM_ERROR_NOT_ENABLED = -12,
  WEBRTC_APM_ERROR_BAD_STREAM_PARAMETER_WARNING = -13
} webrtc_apm_error;

// 多声道 capture 音频降混为单声道的方式。
typedef enum webrtc_apm_capture_downmix_method {
  WEBRTC_APM_DOWNMIX_AVERAGE_CHANNELS = 0,
  WEBRTC_APM_DOWNMIX_USE_FIRST_CHANNEL = 1
} webrtc_apm_capture_downmix_method;

// 噪声抑制强度。
typedef enum webrtc_apm_noise_suppression_level {
  WEBRTC_APM_NS_LEVEL_LOW = 0,
  WEBRTC_APM_NS_LEVEL_MODERATE = 1,
  WEBRTC_APM_NS_LEVEL_HIGH = 2,
  WEBRTC_APM_NS_LEVEL_VERY_HIGH = 3
} webrtc_apm_noise_suppression_level;

// AGC1（传统自动增益控制）的工作模式。
typedef enum webrtc_apm_gain_controller1_mode {
  WEBRTC_APM_AGC1_ADAPTIVE_ANALOG = 0,
  WEBRTC_APM_AGC1_ADAPTIVE_DIGITAL = 1,
  WEBRTC_APM_AGC1_FIXED_DIGITAL = 2
} webrtc_apm_gain_controller1_mode;

// AGC1 削波预测器的工作模式。
typedef enum webrtc_apm_clipping_predictor_mode {
  WEBRTC_APM_CLIPPING_EVENT_PREDICTION = 0,
  WEBRTC_APM_ADAPTIVE_STEP_CLIPPING_PEAK_PREDICTION = 1,
  WEBRTC_APM_FIXED_STEP_CLIPPING_PEAK_PREDICTION = 2
} webrtc_apm_clipping_predictor_mode;

// APM 配置。字段与 C++ 侧 webrtc::AudioProcessing::Config 的非废弃字段一一对应；
// 字段按组件分组，bool 一律用 int 表示（0/1）。
//
// 不要用 {0} 或 memset 作为“默认配置”：部分字段的默认值不是 0。请先调用
// webrtc_apm_config_init() 获取默认值，再按需修改。
typedef struct webrtc_apm_config {
  // Pipeline：内部处理流水线。
  int maximum_internal_processing_rate;  // 32000 或 48000，默认 48000
  int multi_channel_render;              // 默认 0
  int multi_channel_capture;             // 默认 0
  int capture_downmix_method;            // webrtc_apm_capture_downmix_method

  // 前置放大器。
  int pre_amplifier_enabled;
  float pre_amplifier_fixed_gain_factor;  // 默认 1.0

  // Capture 电平调整（与前置放大器互斥使用）。
  int capture_level_adjustment_enabled;
  float capture_level_adjustment_pre_gain_factor;   // 默认 1.0
  float capture_level_adjustment_post_gain_factor;  // 默认 1.0
  int analog_mic_gain_emulation_enabled;
  int analog_mic_gain_emulation_initial_level;  // 默认 255

  // 高通滤波。
  int high_pass_filter_enabled;
  int high_pass_filter_apply_in_full_band;  // 默认 1

  // 回声消除（AEC3）。
  int echo_canceller_enabled;
  int echo_canceller_mobile_mode;
  int echo_canceller_export_linear_aec_output;
  int echo_canceller_enforce_high_pass_filtering;  // 默认 1

  // 噪声抑制。
  int noise_suppression_enabled;
  int noise_suppression_level;  // 默认 1（WEBRTC_APM_NS_LEVEL_MODERATE）
  int noise_suppression_analyze_linear_aec_output_when_available;

  // AGC1。
  int gain_controller1_enabled;
  int gain_controller1_mode;                    // 默认 0（ADAPTIVE_ANALOG）
  int gain_controller1_target_level_dbfs;       // 默认 3
  int gain_controller1_compression_gain_db;     // 默认 9
  int gain_controller1_enable_limiter;          // 默认 1
  int gain_controller1_analog_gain_controller_enabled;  // 默认 1
  int gain_controller1_clipped_level_min;       // 默认 70
  int gain_controller1_enable_digital_adaptive; // 默认 1
  int gain_controller1_clipped_level_step;      // 默认 15
  float gain_controller1_clipped_ratio_threshold;  // 默认 0.1
  int gain_controller1_clipped_wait_frames;     // 默认 300

  // AGC1 削波预测器。
  int clipping_predictor_enabled;
  int clipping_predictor_mode;                   // 默认 0
  int clipping_predictor_window_length;          // 默认 5
  int clipping_predictor_reference_window_length;  // 默认 5
  int clipping_predictor_reference_window_delay;   // 默认 5
  float clipping_predictor_clipping_threshold;     // 默认 -1.0
  float clipping_predictor_crest_factor_margin;    // 默认 3.0
  int clipping_predictor_use_predicted_step;       // 默认 1

  // AGC2。
  int gain_controller2_enabled;
  int gain_controller2_input_volume_controller_enabled;
  int gain_controller2_adaptive_digital_enabled;
  float gain_controller2_adaptive_digital_headroom_db;    // 默认 5.0
  float gain_controller2_adaptive_digital_max_gain_db;    // 默认 50.0
  float gain_controller2_adaptive_digital_initial_gain_db;  // 默认 15.0
  float gain_controller2_adaptive_digital_max_gain_change_db_per_second;  // 默认 6.0
  float gain_controller2_adaptive_digital_max_output_noise_level_dbfs;  // 默认 -50.0
  float gain_controller2_fixed_digital_gain_db;  // 默认 0.0
} webrtc_apm_config;

// 统计信息。C++ 侧的可选字段用对应的 has_ 标志表示是否存在；不存在的字段值为 0。
//
// 当前基线（WebRTC M131）上只有 AEC3 相关的三个字段可能非零，其余字段恒为 0，
// 不要依赖：
//   - echo_return_loss / echo_return_loss_enhancement / delay_ms：
//     需要启用 echo_canceller（非 mobile_mode）并输入 render 参考信号；
//   - voice_detected：上游已移除内置 VAD，且不再上报该统计；
//   - divergent_filter_fraction / delay_median_ms /
//     delay_standard_deviation_ms：底层已无赋值来源；
//   - residual_echo_likelihood / residual_echo_likelihood_recent_max：
//     需要注入 EchoDetector，本 C API 未注入，因此恒为 0。
//
// APM 不提供 RMS/SNR/VAD 结果；这些指标需要调用方从 PCM 自行计算。
typedef struct webrtc_apm_statistics {
  int has_voice_detected;
  int voice_detected;  // 0/1

  int has_echo_return_loss;
  double echo_return_loss;

  int has_echo_return_loss_enhancement;
  double echo_return_loss_enhancement;

  int has_divergent_filter_fraction;
  double divergent_filter_fraction;

  int has_delay_median_ms;
  int32_t delay_median_ms;

  int has_delay_standard_deviation_ms;
  int32_t delay_standard_deviation_ms;

  int has_residual_echo_likelihood;
  double residual_echo_likelihood;

  int has_residual_echo_likelihood_recent_max;
  double residual_echo_likelihood_recent_max;

  int has_delay_ms;
  int32_t delay_ms;
} webrtc_apm_statistics;

// 用 APM 的默认配置填充 config（与 C++ 默认值逐字段一致）。config 为 NULL 时
// 不做任何事。
RTC_EXPORT void webrtc_apm_config_init(webrtc_apm_config* config);

// 创建 APM 实例。config 为 NULL 时使用默认配置（所有组件关闭）。
// 失败返回 NULL（例如内存不足）；成功返回的句柄必须用 webrtc_apm_destroy()
// 释放。
RTC_EXPORT webrtc_apm* webrtc_apm_create(const webrtc_apm_config* config);

// 销毁 APM 实例。apm 为 NULL 时不做任何事。
RTC_EXPORT void webrtc_apm_destroy(webrtc_apm* apm);

// 应用配置。返回 WEBRTC_APM_ERROR_NONE 或负的错误码。
// 处理过程中重新配置可能重置部分子模块，建议只在初始化或必要时调用；运行期
// 微调优先使用 webrtc_apm_set_capture_pre_gain() 等 runtime 接口。
RTC_EXPORT int webrtc_apm_apply_config(webrtc_apm* apm,
                                       const webrtc_apm_config* config);

// 重置内部状态，保留全部配置。开始处理新音频流前可以调用；创建后第一次处理
// 前不要求调用。
RTC_EXPORT int webrtc_apm_initialize(webrtc_apm* apm);

// 返回每声道一帧（约 10 ms）的样本数：sample_rate_hz / 100。
// 例如 48000 -> 480，16000 -> 160，44100 -> 441。采样率非法（<= 0）返回 0。
//
// 调用 process_stream() 时，每个声道的输入/输出样本数必须恰好等于该值。
RTC_EXPORT int webrtc_apm_frame_size(int sample_rate_hz);

// 处理一帧近端（capture）音频。int16 版本为交错布局，input/output 采样率相同。
// input_channels 与 output_channels 必须为正；output_channels 必须是 1 或等于
// input_channels。src 与 dest 可以指向同一块内存（原地处理）。input_channels
// 为 2 等且 output_channels 为 1 时执行降混。
//
// int16 版本只支持 8000/16000/32000/48000 的 native rate。
// 返回 WEBRTC_APM_ERROR_NONE 或负的错误码。
RTC_EXPORT int webrtc_apm_process_stream(webrtc_apm* apm, const int16_t* src,
                                         int sample_rate_hz, int input_channels,
                                         int16_t* dest, int output_channels);

// 处理一帧近端（capture）音频。float 版本为分声道指针数组，样本范围 [-1, 1]。
// 其余约束与 int16 版本相同；float 接口支持 8000 到 384000 的任意采样率。
RTC_EXPORT int webrtc_apm_process_stream_float(
    webrtc_apm* apm, const float* const* src, int sample_rate_hz,
    int input_channels, float* const* dest, int output_channels);

// 处理一帧远端（render）音频，作为回声消除的参考信号。参数约束同
// webrtc_apm_process_stream()。即使不需要 render 输出，也必须提供 dest；
// 可以把 dest 指向 src（原地处理）。
RTC_EXPORT int webrtc_apm_process_reverse_stream(
    webrtc_apm* apm, const int16_t* src, int sample_rate_hz, int input_channels,
    int16_t* dest, int output_channels);

// float 版本的远端（render）处理。
RTC_EXPORT int webrtc_apm_process_reverse_stream_float(
    webrtc_apm* apm, const float* const* src, int sample_rate_hz,
    int input_channels, float* const* dest, int output_channels);

// 只分析一帧远端（render）音频，不产生输出。用于只需要更新 AEC 参考信号分析
// 状态、但不需要 render 输出的场景。
RTC_EXPORT int webrtc_apm_analyze_reverse_stream_float(
    webrtc_apm* apm, const float* const* src, int sample_rate_hz,
    int num_channels);

// 设置 render 与 capture 之间的延迟（单位 ms）。启用回声消除时必须设置。
// 返回 WEBRTC_APM_ERROR_NONE，或参数越界时的 warning/错误码。
RTC_EXPORT int webrtc_apm_set_stream_delay_ms(webrtc_apm* apm, int delay_ms);

// 读取当前设置的延迟。成功时写入 delay_ms 并返回 WEBRTC_APM_ERROR_NONE。
RTC_EXPORT int webrtc_apm_get_stream_delay_ms(const webrtc_apm* apm,
                                              int* delay_ms);

// 传入当前音频硬件（HAL）的模拟电平，范围 [0, 255]。启用 AGC1 的
// ADAPTIVE_ANALOG 模式时必须每帧调用。
RTC_EXPORT int webrtc_apm_set_stream_analog_level(webrtc_apm* apm, int level);

// 读取 AGC 推荐的新模拟电平。调用方负责把它应用到音频硬件。
RTC_EXPORT int webrtc_apm_get_recommended_stream_analog_level(
    webrtc_apm* apm, int* level);

// 标记本帧是否发生按键事件（0/1）。
RTC_EXPORT int webrtc_apm_set_stream_key_pressed(webrtc_apm* apm,
                                                 int key_pressed);

// 告知 APM 输出是否会被静音或不被使用（0/1）。默认 0。
RTC_EXPORT int webrtc_apm_set_output_will_be_muted(webrtc_apm* apm, int muted);

// 运行期设置 capture 前置增益。等价于 C++ 的
// RuntimeSetting::CreateCapturePreGain()。
RTC_EXPORT int webrtc_apm_set_capture_pre_gain(webrtc_apm* apm, float gain);

// 运行期设置 AGC1 的压缩增益（dB），范围 [0, 90]。等价于 C++ 的
// RuntimeSetting::CreateCompressionGainDb()。
RTC_EXPORT int webrtc_apm_set_compression_gain_db(webrtc_apm* apm, int gain_db);

// 获取统计信息。has_remote_tracks 非 0 表示当前存在远端音轨（通话中），
// 部分统计只在该场景下才有意义。statistics 会先被清零，再按实际可用字段填写。
RTC_EXPORT int webrtc_apm_get_statistics(webrtc_apm* apm, int has_remote_tracks,
                                         webrtc_apm_statistics* statistics);

// 把错误码转成可读的静态字符串（生命周期与程序一致）。未知错误返回
// "unknown error"。
RTC_EXPORT const char* webrtc_apm_error_to_string(int error);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // MODULES_AUDIO_PROCESSING_INCLUDE_AUDIO_PROCESSING_C_H_
