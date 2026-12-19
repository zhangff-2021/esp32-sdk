#include <math.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "esp_err.h"
#include "codec_init.h"
#include "esp_codec_dev.h"
#include "audio_smoke.h"

static const char *TAG = "audio_smoke";

#define SMOKE_SAMPLE_RATE       16000
#define SMOKE_CHANNELS          2
#define SMOKE_FRAME_SAMPLES     320
#define SMOKE_FRAME_MS          20
#define SMOKE_RECORD_FRAMES     25
#define SMOKE_PLAY_FRAMES       25
#define SMOKE_TONE_HZ           440
#define SMOKE_TONE_AMPLITUDE    6000
#define SMOKE_PI                3.14159265358979323846

static void audio_smoke_record(esp_codec_dev_handle_t record)
{
    esp_codec_dev_sample_info_t in_info = {
        .sample_rate = SMOKE_SAMPLE_RATE,
        .channel = 4,
        .bits_per_sample = 16,
        .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0) | ESP_CODEC_DEV_MAKE_CHANNEL_MASK(1),
    };
    esp_err_t err = esp_codec_dev_open(record, &in_info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "record open failed: %s", esp_err_to_name(err));
        return;
    }

    int16_t frame[SMOKE_FRAME_SAMPLES * SMOKE_CHANNELS];
    int64_t energy = 0;
    int32_t peak = 0;
    int32_t nonzero = 0;
    int32_t samples = 0;
    int32_t failed_frames = 0;

    for (int i = 0; i < SMOKE_RECORD_FRAMES; ++i) {
        memset(frame, 0, sizeof(frame));
        err = esp_codec_dev_read(record, frame, sizeof(frame));
        if (err != ESP_OK) {
            failed_frames++;
            continue;
        }
        for (int j = 0; j < SMOKE_FRAME_SAMPLES; ++j) {
            int32_t mic = frame[j * SMOKE_CHANNELS];
            int32_t abs_mic = mic < 0 ? -mic : mic;
            energy += (int64_t)mic * mic;
            if (abs_mic > peak) {
                peak = abs_mic;
            }
            if (mic != 0) {
                nonzero++;
            }
            samples++;
        }
    }
    esp_codec_dev_close(record);

    int32_t rms = samples > 0 ? (int32_t)sqrt((double)energy / samples) : 0;
    ESP_LOGI(TAG, "record done frames=%d failed=%d samples=%d peak=%d rms=%d nonzero=%d",
             SMOKE_RECORD_FRAMES, failed_frames, samples, (int)peak, (int)rms, (int)nonzero);
}

static void audio_smoke_play(esp_codec_dev_handle_t play)
{
    esp_codec_dev_sample_info_t out_info = {
        .sample_rate = SMOKE_SAMPLE_RATE,
        .channel = 1,
        .bits_per_sample = 16,
    };
    esp_err_t err = esp_codec_dev_open(play, &out_info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "playback open failed: %s", esp_err_to_name(err));
        return;
    }
    esp_codec_dev_set_out_vol(play, 60.0);

    int16_t frame[SMOKE_FRAME_SAMPLES];
    int32_t failed_frames = 0;
    int32_t phase = 0;
    int32_t phase_step = (int32_t)((double)SMOKE_TONE_HZ * 2.0 * SMOKE_PI * SMOKE_FRAME_SAMPLES / SMOKE_SAMPLE_RATE);
    int32_t phase_full = (int32_t)(2.0 * SMOKE_PI * 1000000.0);

    for (int i = 0; i < SMOKE_PLAY_FRAMES; ++i) {
        for (int j = 0; j < SMOKE_FRAME_SAMPLES; ++j) {
            double angle = (double)phase * 2.0 * SMOKE_PI / phase_full;
            frame[j] = (int16_t)(sin(angle) * SMOKE_TONE_AMPLITUDE);
            phase = (phase + phase_step) % phase_full;
        }
        err = esp_codec_dev_write(play, frame, sizeof(frame));
        if (err != ESP_OK) {
            failed_frames++;
        }
    }
    esp_codec_dev_close(play);
    ESP_LOGI(TAG, "playback done frames=%d failed=%d tone_hz=%d",
             SMOKE_PLAY_FRAMES, failed_frames, SMOKE_TONE_HZ);
}

void audio_smoke_run(void)
{
    esp_codec_dev_handle_t record = get_record_handle();
    esp_codec_dev_handle_t play = get_playback_handle();
    ESP_LOGI(TAG, "start record=%p play=%p", record, play);
    if (record == NULL || play == NULL) {
        ESP_LOGE(TAG, "codec handles missing");
        return;
    }
    audio_smoke_record(record);
    audio_smoke_play(play);
    ESP_LOGI(TAG, "done");
}
