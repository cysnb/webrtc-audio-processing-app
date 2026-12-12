/*
 *  Copyright (c) 2026 The webrtc-audio-processing authors. All Rights Reserved.
 *
 *  纯 C 语言的示例：用 C API 对两个 raw PCM 文件做离线回声消除。
 *  输入/输出均为 48 kHz、单声道、S16LE、约 10 ms 一帧。
 *
 *  用法：run-offline-c <play_file> <rec_file> <out_file>
 */

#include <stdio.h>
#include <stdlib.h>

#include <modules/audio_processing/include/audio_processing_c.h>

#define SAMPLE_RATE 48000
#define NUM_CHANNELS 1
#define FRAME_SAMPLES (SAMPLE_RATE / 100)  /* 10 ms */

int main(int argc, char** argv) {
  if (argc != 4) {
    fprintf(stderr, "Usage: %s <play_file> <rec_file> <out_file>\n", argv[0]);
    return EXIT_FAILURE;
  }

  FILE* play_file = fopen(argv[1], "rb");
  if (play_file == NULL) {
    fprintf(stderr, "Failed to open %s\n", argv[1]);
    return EXIT_FAILURE;
  }
  FILE* rec_file = fopen(argv[2], "rb");
  if (rec_file == NULL) {
    fprintf(stderr, "Failed to open %s\n", argv[2]);
    fclose(play_file);
    return EXIT_FAILURE;
  }
  FILE* out_file = fopen(argv[3], "wb");
  if (out_file == NULL) {
    fprintf(stderr, "Failed to open %s\n", argv[3]);
    fclose(play_file);
    fclose(rec_file);
    return EXIT_FAILURE;
  }

  webrtc_apm_config config;
  webrtc_apm_config_init(&config);
  config.echo_canceller_enabled = 1;
  config.gain_controller1_enabled = 1;
  config.gain_controller1_mode = WEBRTC_APM_AGC1_ADAPTIVE_ANALOG;
  config.gain_controller2_enabled = 1;
  config.high_pass_filter_enabled = 1;

  webrtc_apm* apm = webrtc_apm_create(&config);
  if (apm == NULL) {
    fprintf(stderr, "Failed to create APM\n");
    fclose(play_file);
    fclose(rec_file);
    fclose(out_file);
    return EXIT_FAILURE;
  }

  /* 启用回声消除时必须告知 render 与 capture 之间的延迟。 */
  int error = webrtc_apm_set_stream_delay_ms(apm, 0);
  if (error != WEBRTC_APM_ERROR_NONE &&
      error != WEBRTC_APM_ERROR_BAD_STREAM_PARAMETER_WARNING) {
    fprintf(stderr, "set_stream_delay_ms failed: %s\n",
            webrtc_apm_error_to_string(error));
  }

  int16_t play_frame[FRAME_SAMPLES];
  int16_t rec_frame[FRAME_SAMPLES];
  int exit_code = EXIT_SUCCESS;

  while (1) {
    const size_t play_read =
        fread(play_frame, sizeof(play_frame[0]), FRAME_SAMPLES, play_file);
    const size_t rec_read =
        fread(rec_frame, sizeof(rec_frame[0]), FRAME_SAMPLES, rec_file);
    if (play_read != FRAME_SAMPLES || rec_read != FRAME_SAMPLES) {
      break;
    }

    /* AGC1 的 ADAPTIVE_ANALOG 模式要求每帧传入当前模拟电平。 */
    webrtc_apm_set_stream_analog_level(apm, 127);

    error = webrtc_apm_process_reverse_stream(apm, play_frame, SAMPLE_RATE,
                                              NUM_CHANNELS, play_frame,
                                              NUM_CHANNELS);
    if (error != WEBRTC_APM_ERROR_NONE) {
      fprintf(stderr, "process_reverse_stream failed: %s\n",
              webrtc_apm_error_to_string(error));
      exit_code = EXIT_FAILURE;
      break;
    }

    error = webrtc_apm_process_stream(apm, rec_frame, SAMPLE_RATE, NUM_CHANNELS,
                                      rec_frame, NUM_CHANNELS);
    if (error != WEBRTC_APM_ERROR_NONE) {
      fprintf(stderr, "process_stream failed: %s\n",
              webrtc_apm_error_to_string(error));
      exit_code = EXIT_FAILURE;
      break;
    }

    /* 真实客户端应把推荐电平应用到音频硬件；离线处理只读取一次。 */
    int recommended_level = 0;
    webrtc_apm_get_recommended_stream_analog_level(apm, &recommended_level);

    if (fwrite(rec_frame, sizeof(rec_frame[0]), FRAME_SAMPLES, out_file) !=
        FRAME_SAMPLES) {
      fprintf(stderr, "Failed to write output\n");
      exit_code = EXIT_FAILURE;
      break;
    }
  }

  if (ferror(play_file) || ferror(rec_file)) {
    fprintf(stderr, "Failed to read input\n");
    exit_code = EXIT_FAILURE;
  }

  webrtc_apm_destroy(apm);
  fclose(play_file);
  fclose(rec_file);
  if (fclose(out_file) != 0) {
    fprintf(stderr, "Failed to close output\n");
    exit_code = EXIT_FAILURE;
  }
  return exit_code;
}
