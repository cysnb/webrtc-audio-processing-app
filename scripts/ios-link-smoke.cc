// iOS 静态库链接冒烟测试：验证 C++ API 与 C API 的符号完整、可被真实调用。
// 仅参与链接，不在设备/模拟器上运行。
#include <stdint.h>

#include <modules/audio_processing/include/audio_processing.h>
#include <modules/audio_processing/include/audio_processing_c.h>

int main() {
  rtc::scoped_refptr<webrtc::AudioProcessing> apm =
      webrtc::AudioProcessingBuilder().Create();
  if (!apm) {
    return 1;
  }

  // C API 路径：创建、处理一帧、读统计、销毁。
  webrtc_apm_config config;
  webrtc_apm_config_init(&config);
  config.noise_suppression_enabled = 1;
  config.high_pass_filter_enabled = 1;

  webrtc_apm* c_apm = webrtc_apm_create(&config);
  if (c_apm == nullptr) {
    return 2;
  }

  int16_t frame[480] = {0};
  if (webrtc_apm_process_stream(c_apm, frame, 48000, 1, frame, 1) !=
      WEBRTC_APM_ERROR_NONE) {
    webrtc_apm_destroy(c_apm);
    return 3;
  }

  webrtc_apm_statistics statistics;
  if (webrtc_apm_get_statistics(c_apm, 0, &statistics) !=
      WEBRTC_APM_ERROR_NONE) {
    webrtc_apm_destroy(c_apm);
    return 4;
  }

  webrtc_apm_destroy(c_apm);
  return 0;
}
