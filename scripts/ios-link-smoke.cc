// iOS 静态库链接冒烟测试：验证符号完整、可被真实调用。
// 仅参与链接，不在设备/模拟器上运行。
#include <modules/audio_processing/include/audio_processing.h>

int main() {
  rtc::scoped_refptr<webrtc::AudioProcessing> apm =
      webrtc::AudioProcessingBuilder().Create();
  return apm ? 0 : 1;
}
