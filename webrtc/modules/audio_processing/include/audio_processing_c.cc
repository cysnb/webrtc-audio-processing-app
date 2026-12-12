/*
 *  Copyright (c) 2026 The webrtc-audio-processing authors. All Rights Reserved.
 *
 *  本文件是 webrtc-audio-processing 下游 fork 新增的 C API 实现，不属于上游
 *  WebRTC 代码。许可证与仓库其他文件一致，见根目录 COPYING。
 */

#include "modules/audio_processing/include/audio_processing_c.h"

#include <cstring>
#include <new>

#include "api/audio/audio_processing.h"
#include "api/scoped_refptr.h"

// 保证 C 枚举的数值与 C++ 侧一致，避免同步上游时静默漂移。
static_assert(
    static_cast<int>(webrtc::AudioProcessing::Config::Pipeline::DownmixMethod::
                         kAverageChannels) ==
        WEBRTC_APM_DOWNMIX_AVERAGE_CHANNELS,
    "downmix method enum mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::Config::Pipeline::DownmixMethod::
                         kUseFirstChannel) ==
        WEBRTC_APM_DOWNMIX_USE_FIRST_CHANNEL,
    "downmix method enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::NoiseSuppression::kLow) ==
                  WEBRTC_APM_NS_LEVEL_LOW,
              "noise suppression level enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::NoiseSuppression::kModerate) ==
                  WEBRTC_APM_NS_LEVEL_MODERATE,
              "noise suppression level enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::NoiseSuppression::kHigh) ==
                  WEBRTC_APM_NS_LEVEL_HIGH,
              "noise suppression level enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::NoiseSuppression::kVeryHigh) ==
                  WEBRTC_APM_NS_LEVEL_VERY_HIGH,
              "noise suppression level enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::GainController1::
                      kAdaptiveAnalog) == WEBRTC_APM_AGC1_ADAPTIVE_ANALOG,
              "AGC1 mode enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::GainController1::
                      kAdaptiveDigital) == WEBRTC_APM_AGC1_ADAPTIVE_DIGITAL,
              "AGC1 mode enum mismatch");
static_assert(static_cast<int>(
                  webrtc::AudioProcessing::Config::GainController1::
                      kFixedDigital) == WEBRTC_APM_AGC1_FIXED_DIGITAL,
              "AGC1 mode enum mismatch");
static_assert(
    static_cast<int>(
        webrtc::AudioProcessing::Config::GainController1::AnalogGainController::
            ClippingPredictor::kClippingEventPrediction) ==
        WEBRTC_APM_CLIPPING_EVENT_PREDICTION,
    "clipping predictor mode enum mismatch");
static_assert(
    static_cast<int>(
        webrtc::AudioProcessing::Config::GainController1::AnalogGainController::
            ClippingPredictor::kAdaptiveStepClippingPeakPrediction) ==
        WEBRTC_APM_ADAPTIVE_STEP_CLIPPING_PEAK_PREDICTION,
    "clipping predictor mode enum mismatch");
static_assert(
    static_cast<int>(
        webrtc::AudioProcessing::Config::GainController1::AnalogGainController::
            ClippingPredictor::kFixedStepClippingPeakPrediction) ==
        WEBRTC_APM_FIXED_STEP_CLIPPING_PEAK_PREDICTION,
    "clipping predictor mode enum mismatch");

static_assert(
    static_cast<int>(webrtc::AudioProcessing::kNoError) ==
        WEBRTC_APM_ERROR_NONE,
    "error code mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::kNullPointerError) ==
        WEBRTC_APM_ERROR_NULL_POINTER,
    "error code mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::kBadParameterError) ==
        WEBRTC_APM_ERROR_BAD_PARAMETER,
    "error code mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::kBadSampleRateError) ==
        WEBRTC_APM_ERROR_BAD_SAMPLE_RATE,
    "error code mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::kBadNumberChannelsError) ==
        WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS,
    "error code mismatch");
static_assert(
    static_cast<int>(webrtc::AudioProcessing::kBadStreamParameterWarning) ==
        WEBRTC_APM_ERROR_BAD_STREAM_PARAMETER_WARNING,
    "error code mismatch");

// 不透明句柄的唯一实现。用引用计数持有 AudioProcessing，销毁句柄即释放引用。
struct webrtc_apm {
  rtc::scoped_refptr<webrtc::AudioProcessing> apm;
};

namespace {

int Clamp(int value, int lowest, int highest) {
  if (value < lowest) {
    return lowest;
  }
  if (value > highest) {
    return highest;
  }
  return value;
}

// 把 C 配置映射到 C++ 配置。字段一一对应；枚举字段做防御性 clamp，其余数值
// 原样传递（取值范围由 APM 子模块决定）。
void ConvertConfig(const webrtc_apm_config& in,
                   webrtc::AudioProcessing::Config* out) {
  *out = webrtc::AudioProcessing::Config();

  out->pipeline.maximum_internal_processing_rate =
      in.maximum_internal_processing_rate;
  out->pipeline.multi_channel_render = in.multi_channel_render != 0;
  out->pipeline.multi_channel_capture = in.multi_channel_capture != 0;
  out->pipeline.capture_downmix_method =
      static_cast<webrtc::AudioProcessing::Config::Pipeline::DownmixMethod>(
          Clamp(in.capture_downmix_method, 0, 1));

  out->pre_amplifier.enabled = in.pre_amplifier_enabled != 0;
  out->pre_amplifier.fixed_gain_factor = in.pre_amplifier_fixed_gain_factor;

  out->capture_level_adjustment.enabled =
      in.capture_level_adjustment_enabled != 0;
  out->capture_level_adjustment.pre_gain_factor =
      in.capture_level_adjustment_pre_gain_factor;
  out->capture_level_adjustment.post_gain_factor =
      in.capture_level_adjustment_post_gain_factor;
  out->capture_level_adjustment.analog_mic_gain_emulation.enabled =
      in.analog_mic_gain_emulation_enabled != 0;
  out->capture_level_adjustment.analog_mic_gain_emulation.initial_level =
      in.analog_mic_gain_emulation_initial_level;

  out->high_pass_filter.enabled = in.high_pass_filter_enabled != 0;
  out->high_pass_filter.apply_in_full_band =
      in.high_pass_filter_apply_in_full_band != 0;

  out->echo_canceller.enabled = in.echo_canceller_enabled != 0;
  out->echo_canceller.mobile_mode = in.echo_canceller_mobile_mode != 0;
  out->echo_canceller.export_linear_aec_output =
      in.echo_canceller_export_linear_aec_output != 0;
  out->echo_canceller.enforce_high_pass_filtering =
      in.echo_canceller_enforce_high_pass_filtering != 0;

  out->noise_suppression.enabled = in.noise_suppression_enabled != 0;
  out->noise_suppression.level =
      static_cast<webrtc::AudioProcessing::Config::NoiseSuppression::Level>(
          Clamp(in.noise_suppression_level, 0, 3));
  out->noise_suppression.analyze_linear_aec_output_when_available =
      in.noise_suppression_analyze_linear_aec_output_when_available != 0;

  out->gain_controller1.enabled = in.gain_controller1_enabled != 0;
  out->gain_controller1.mode =
      static_cast<webrtc::AudioProcessing::Config::GainController1::Mode>(
          Clamp(in.gain_controller1_mode, 0, 2));
  out->gain_controller1.target_level_dbfs =
      in.gain_controller1_target_level_dbfs;
  out->gain_controller1.compression_gain_db =
      in.gain_controller1_compression_gain_db;
  out->gain_controller1.enable_limiter =
      in.gain_controller1_enable_limiter != 0;
  out->gain_controller1.analog_gain_controller.enabled =
      in.gain_controller1_analog_gain_controller_enabled != 0;
  out->gain_controller1.analog_gain_controller.clipped_level_min =
      in.gain_controller1_clipped_level_min;
  out->gain_controller1.analog_gain_controller.enable_digital_adaptive =
      in.gain_controller1_enable_digital_adaptive != 0;
  out->gain_controller1.analog_gain_controller.clipped_level_step =
      in.gain_controller1_clipped_level_step;
  out->gain_controller1.analog_gain_controller.clipped_ratio_threshold =
      in.gain_controller1_clipped_ratio_threshold;
  out->gain_controller1.analog_gain_controller.clipped_wait_frames =
      in.gain_controller1_clipped_wait_frames;

  auto* clipping_predictor =
      &out->gain_controller1.analog_gain_controller.clipping_predictor;
  clipping_predictor->enabled = in.clipping_predictor_enabled != 0;
  clipping_predictor->mode = static_cast<
      webrtc::AudioProcessing::Config::GainController1::AnalogGainController::
          ClippingPredictor::Mode>(Clamp(in.clipping_predictor_mode, 0, 2));
  clipping_predictor->window_length = in.clipping_predictor_window_length;
  clipping_predictor->reference_window_length =
      in.clipping_predictor_reference_window_length;
  clipping_predictor->reference_window_delay =
      in.clipping_predictor_reference_window_delay;
  clipping_predictor->clipping_threshold =
      in.clipping_predictor_clipping_threshold;
  clipping_predictor->crest_factor_margin =
      in.clipping_predictor_crest_factor_margin;
  clipping_predictor->use_predicted_step =
      in.clipping_predictor_use_predicted_step != 0;

  out->gain_controller2.enabled = in.gain_controller2_enabled != 0;
  out->gain_controller2.input_volume_controller.enabled =
      in.gain_controller2_input_volume_controller_enabled != 0;
  out->gain_controller2.adaptive_digital.enabled =
      in.gain_controller2_adaptive_digital_enabled != 0;
  out->gain_controller2.adaptive_digital.headroom_db =
      in.gain_controller2_adaptive_digital_headroom_db;
  out->gain_controller2.adaptive_digital.max_gain_db =
      in.gain_controller2_adaptive_digital_max_gain_db;
  out->gain_controller2.adaptive_digital.initial_gain_db =
      in.gain_controller2_adaptive_digital_initial_gain_db;
  out->gain_controller2.adaptive_digital.max_gain_change_db_per_second =
      in.gain_controller2_adaptive_digital_max_gain_change_db_per_second;
  out->gain_controller2.adaptive_digital.max_output_noise_level_dbfs =
      in.gain_controller2_adaptive_digital_max_output_noise_level_dbfs;
  out->gain_controller2.fixed_digital.gain_db =
      in.gain_controller2_fixed_digital_gain_db;
}

// 流参数与缓冲区的基础校验（不含 dest 判空）。
int ValidateStreamArguments(const webrtc_apm* apm, const void* src,
                            int sample_rate_hz, int input_channels,
                            int output_channels) {
  if (apm == nullptr || src == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  if (sample_rate_hz <= 0) {
    return WEBRTC_APM_ERROR_BAD_SAMPLE_RATE;
  }
  if (input_channels <= 0 || output_channels <= 0) {
    return WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS;
  }
  // APM 只允许输出单声道或与输入相同的声道数。必须在调用 APM 前拦截：否则
  // APM 会按 output_channels 写入 dest，调用方按较小缓冲区准备时会越界。
  if (output_channels != 1 && output_channels != input_channels) {
    return WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS;
  }
  return WEBRTC_APM_ERROR_NONE;
}

// float 版本逐声道检查指针。
int ValidateFloatBuffers(const float* const* src, int input_channels,
                         const float* const* dest, int output_channels) {
  if (src == nullptr || dest == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  for (int ch = 0; ch < input_channels; ++ch) {
    if (src[ch] == nullptr) {
      return WEBRTC_APM_ERROR_NULL_POINTER;
    }
  }
  for (int ch = 0; ch < output_channels; ++ch) {
    if (dest[ch] == nullptr) {
      return WEBRTC_APM_ERROR_NULL_POINTER;
    }
  }
  return WEBRTC_APM_ERROR_NONE;
}

}  // namespace

extern "C" {

void webrtc_apm_config_init(webrtc_apm_config* config) {
  if (config == nullptr) {
    return;
  }
  // 先清零，再显式写入所有非零默认值；与 C++ AudioProcessing::Config 的默认
  // 值逐字段一致。
  std::memset(config, 0, sizeof(*config));

  config->maximum_internal_processing_rate = 48000;

  config->pre_amplifier_fixed_gain_factor = 1.0f;

  config->capture_level_adjustment_pre_gain_factor = 1.0f;
  config->capture_level_adjustment_post_gain_factor = 1.0f;
  config->analog_mic_gain_emulation_initial_level = 255;

  config->high_pass_filter_apply_in_full_band = 1;

  config->echo_canceller_enforce_high_pass_filtering = 1;

  config->noise_suppression_level = WEBRTC_APM_NS_LEVEL_MODERATE;

  config->gain_controller1_mode = WEBRTC_APM_AGC1_ADAPTIVE_ANALOG;
  config->gain_controller1_target_level_dbfs = 3;
  config->gain_controller1_compression_gain_db = 9;
  config->gain_controller1_enable_limiter = 1;
  config->gain_controller1_analog_gain_controller_enabled = 1;
  config->gain_controller1_clipped_level_min = 70;
  config->gain_controller1_enable_digital_adaptive = 1;
  config->gain_controller1_clipped_level_step = 15;
  config->gain_controller1_clipped_ratio_threshold = 0.1f;
  config->gain_controller1_clipped_wait_frames = 300;

  config->clipping_predictor_mode = WEBRTC_APM_CLIPPING_EVENT_PREDICTION;
  config->clipping_predictor_window_length = 5;
  config->clipping_predictor_reference_window_length = 5;
  config->clipping_predictor_reference_window_delay = 5;
  config->clipping_predictor_clipping_threshold = -1.0f;
  config->clipping_predictor_crest_factor_margin = 3.0f;
  config->clipping_predictor_use_predicted_step = 1;

  config->gain_controller2_adaptive_digital_headroom_db = 5.0f;
  config->gain_controller2_adaptive_digital_max_gain_db = 50.0f;
  config->gain_controller2_adaptive_digital_initial_gain_db = 15.0f;
  config->gain_controller2_adaptive_digital_max_gain_change_db_per_second =
      6.0f;
  config->gain_controller2_adaptive_digital_max_output_noise_level_dbfs = -50.0f;
  config->gain_controller2_fixed_digital_gain_db = 0.0f;
}

webrtc_apm* webrtc_apm_create(const webrtc_apm_config* config) {
  webrtc_apm* handle = new (std::nothrow) webrtc_apm;
  if (handle == nullptr) {
    return nullptr;
  }

  webrtc::AudioProcessingBuilder builder;
  if (config != nullptr) {
    webrtc::AudioProcessing::Config cpp_config;
    ConvertConfig(*config, &cpp_config);
    builder.SetConfig(cpp_config);
  }

  handle->apm = builder.Create();
  if (handle->apm == nullptr) {
    delete handle;
    return nullptr;
  }
  return handle;
}

void webrtc_apm_destroy(webrtc_apm* apm) { delete apm; }

int webrtc_apm_apply_config(webrtc_apm* apm,
                            const webrtc_apm_config* config) {
  if (apm == nullptr || config == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  webrtc::AudioProcessing::Config cpp_config;
  ConvertConfig(*config, &cpp_config);
  apm->apm->ApplyConfig(cpp_config);
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_initialize(webrtc_apm* apm) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  return apm->apm->Initialize();
}

int webrtc_apm_frame_size(int sample_rate_hz) {
  if (sample_rate_hz <= 0) {
    return 0;
  }
  return webrtc::AudioProcessing::GetFrameSize(sample_rate_hz);
}

int webrtc_apm_process_stream(webrtc_apm* apm, const int16_t* src,
                              int sample_rate_hz, int input_channels,
                              int16_t* dest, int output_channels) {
  const int error = ValidateStreamArguments(apm, src, sample_rate_hz,
                                            input_channels, output_channels);
  if (error != WEBRTC_APM_ERROR_NONE) {
    return error;
  }
  if (dest == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  const webrtc::StreamConfig input_config(sample_rate_hz, input_channels);
  const webrtc::StreamConfig output_config(sample_rate_hz, output_channels);
  return apm->apm->ProcessStream(src, input_config, output_config, dest);
}

int webrtc_apm_process_stream_float(webrtc_apm* apm, const float* const* src,
                                    int sample_rate_hz, int input_channels,
                                    float* const* dest, int output_channels) {
  const int error = ValidateStreamArguments(apm, src, sample_rate_hz,
                                            input_channels, output_channels);
  if (error != WEBRTC_APM_ERROR_NONE) {
    return error;
  }
  const int buffer_error =
      ValidateFloatBuffers(src, input_channels, dest, output_channels);
  if (buffer_error != WEBRTC_APM_ERROR_NONE) {
    return buffer_error;
  }
  const webrtc::StreamConfig input_config(sample_rate_hz, input_channels);
  const webrtc::StreamConfig output_config(sample_rate_hz, output_channels);
  return apm->apm->ProcessStream(src, input_config, output_config, dest);
}

int webrtc_apm_process_reverse_stream(webrtc_apm* apm, const int16_t* src,
                                      int sample_rate_hz, int input_channels,
                                      int16_t* dest, int output_channels) {
  const int error = ValidateStreamArguments(apm, src, sample_rate_hz,
                                            input_channels, output_channels);
  if (error != WEBRTC_APM_ERROR_NONE) {
    return error;
  }
  if (dest == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  const webrtc::StreamConfig input_config(sample_rate_hz, input_channels);
  const webrtc::StreamConfig output_config(sample_rate_hz, output_channels);
  return apm->apm->ProcessReverseStream(src, input_config, output_config, dest);
}

int webrtc_apm_process_reverse_stream_float(webrtc_apm* apm,
                                            const float* const* src,
                                            int sample_rate_hz,
                                            int input_channels,
                                            float* const* dest,
                                            int output_channels) {
  const int error = ValidateStreamArguments(apm, src, sample_rate_hz,
                                            input_channels, output_channels);
  if (error != WEBRTC_APM_ERROR_NONE) {
    return error;
  }
  const int buffer_error =
      ValidateFloatBuffers(src, input_channels, dest, output_channels);
  if (buffer_error != WEBRTC_APM_ERROR_NONE) {
    return buffer_error;
  }
  const webrtc::StreamConfig input_config(sample_rate_hz, input_channels);
  const webrtc::StreamConfig output_config(sample_rate_hz, output_channels);
  return apm->apm->ProcessReverseStream(src, input_config, output_config, dest);
}

int webrtc_apm_analyze_reverse_stream_float(webrtc_apm* apm,
                                            const float* const* src,
                                            int sample_rate_hz,
                                            int num_channels) {
  if (apm == nullptr || src == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  if (sample_rate_hz <= 0) {
    return WEBRTC_APM_ERROR_BAD_SAMPLE_RATE;
  }
  if (num_channels <= 0) {
    return WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS;
  }
  for (int ch = 0; ch < num_channels; ++ch) {
    if (src[ch] == nullptr) {
      return WEBRTC_APM_ERROR_NULL_POINTER;
    }
  }
  return apm->apm->AnalyzeReverseStream(
      src, webrtc::StreamConfig(sample_rate_hz, num_channels));
}

int webrtc_apm_set_stream_delay_ms(webrtc_apm* apm, int delay_ms) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  return apm->apm->set_stream_delay_ms(delay_ms);
}

int webrtc_apm_get_stream_delay_ms(const webrtc_apm* apm, int* delay_ms) {
  if (apm == nullptr || delay_ms == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  *delay_ms = apm->apm->stream_delay_ms();
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_set_stream_analog_level(webrtc_apm* apm, int level) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  apm->apm->set_stream_analog_level(level);
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_get_recommended_stream_analog_level(webrtc_apm* apm,
                                                   int* level) {
  if (apm == nullptr || level == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  *level = apm->apm->recommended_stream_analog_level();
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_set_stream_key_pressed(webrtc_apm* apm, int key_pressed) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  apm->apm->set_stream_key_pressed(key_pressed != 0);
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_set_output_will_be_muted(webrtc_apm* apm, int muted) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  apm->apm->set_output_will_be_muted(muted != 0);
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_set_capture_pre_gain(webrtc_apm* apm, float gain) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  apm->apm->SetRuntimeSetting(
      webrtc::AudioProcessing::RuntimeSetting::CreateCapturePreGain(gain));
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_set_compression_gain_db(webrtc_apm* apm, int gain_db) {
  if (apm == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  if (gain_db < 0 || gain_db > 90) {
    return WEBRTC_APM_ERROR_BAD_PARAMETER;
  }
  apm->apm->SetRuntimeSetting(
      webrtc::AudioProcessing::RuntimeSetting::CreateCompressionGainDb(
          gain_db));
  return WEBRTC_APM_ERROR_NONE;
}

int webrtc_apm_get_statistics(webrtc_apm* apm, int has_remote_tracks,
                              webrtc_apm_statistics* statistics) {
  if (apm == nullptr || statistics == nullptr) {
    return WEBRTC_APM_ERROR_NULL_POINTER;
  }
  std::memset(statistics, 0, sizeof(*statistics));

  const webrtc::AudioProcessingStats stats =
      apm->apm->GetStatistics(has_remote_tracks != 0);
  if (stats.voice_detected.has_value()) {
    statistics->has_voice_detected = 1;
    statistics->voice_detected = *stats.voice_detected ? 1 : 0;
  }
  if (stats.echo_return_loss.has_value()) {
    statistics->has_echo_return_loss = 1;
    statistics->echo_return_loss = *stats.echo_return_loss;
  }
  if (stats.echo_return_loss_enhancement.has_value()) {
    statistics->has_echo_return_loss_enhancement = 1;
    statistics->echo_return_loss_enhancement =
        *stats.echo_return_loss_enhancement;
  }
  if (stats.divergent_filter_fraction.has_value()) {
    statistics->has_divergent_filter_fraction = 1;
    statistics->divergent_filter_fraction =
        *stats.divergent_filter_fraction;
  }
  if (stats.delay_median_ms.has_value()) {
    statistics->has_delay_median_ms = 1;
    statistics->delay_median_ms = *stats.delay_median_ms;
  }
  if (stats.delay_standard_deviation_ms.has_value()) {
    statistics->has_delay_standard_deviation_ms = 1;
    statistics->delay_standard_deviation_ms =
        *stats.delay_standard_deviation_ms;
  }
  if (stats.residual_echo_likelihood.has_value()) {
    statistics->has_residual_echo_likelihood = 1;
    statistics->residual_echo_likelihood = *stats.residual_echo_likelihood;
  }
  if (stats.residual_echo_likelihood_recent_max.has_value()) {
    statistics->has_residual_echo_likelihood_recent_max = 1;
    statistics->residual_echo_likelihood_recent_max =
        *stats.residual_echo_likelihood_recent_max;
  }
  if (stats.delay_ms.has_value()) {
    statistics->has_delay_ms = 1;
    statistics->delay_ms = *stats.delay_ms;
  }
  return WEBRTC_APM_ERROR_NONE;
}

const char* webrtc_apm_error_to_string(int error) {
  switch (error) {
    case WEBRTC_APM_ERROR_NONE:
      return "no error";
    case WEBRTC_APM_ERROR_UNSPECIFIED:
      return "unspecified error";
    case WEBRTC_APM_ERROR_CREATION_FAILED:
      return "creation failed";
    case WEBRTC_APM_ERROR_UNSUPPORTED_COMPONENT:
      return "unsupported component";
    case WEBRTC_APM_ERROR_UNSUPPORTED_FUNCTION:
      return "unsupported function";
    case WEBRTC_APM_ERROR_NULL_POINTER:
      return "null pointer";
    case WEBRTC_APM_ERROR_BAD_PARAMETER:
      return "bad parameter";
    case WEBRTC_APM_ERROR_BAD_SAMPLE_RATE:
      return "bad sample rate";
    case WEBRTC_APM_ERROR_BAD_DATA_LENGTH:
      return "bad data length";
    case WEBRTC_APM_ERROR_BAD_NUMBER_CHANNELS:
      return "bad number of channels";
    case WEBRTC_APM_ERROR_FILE:
      return "file error";
    case WEBRTC_APM_ERROR_STREAM_PARAMETER_NOT_SET:
      return "stream parameter not set";
    case WEBRTC_APM_ERROR_NOT_ENABLED:
      return "not enabled";
    case WEBRTC_APM_ERROR_BAD_STREAM_PARAMETER_WARNING:
      return "bad stream parameter (warning)";
    default:
      return "unknown error";
  }
}

}  // extern "C"
