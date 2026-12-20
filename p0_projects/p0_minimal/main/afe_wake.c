#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "model_path.h"
#include "esp_codec_dev.h"
#include "codec_init.h"

#include "afe_wake.h"

static const char *TAG = "afe_wake";

#define AFE_WAKE_SAMPLE_RATE      16000
#define AFE_WAKE_INPUT_CHANNELS   2
#define AFE_WAKE_INPUT_FORMAT     "MR"
#define AFE_WAKE_FEED_STACK       (8 * 1024)
#define AFE_WAKE_FETCH_STACK      (6 * 1024)
#define AFE_WAKE_RB_SIZE          (512 * 1024)
#define AFE_WAKE_COOLDOWN_MS      3000
#define AFE_WAKE_MIC_GAIN_DB      30.0f
#define AFE_WAKE_REF_GAIN_DB      30.0f
#ifndef CONFIG_LK_P2_AFE_REF_CHANNEL_MASK
#define CONFIG_LK_P2_AFE_REF_CHANNEL_MASK 2
#endif

static const esp_afe_sr_iface_t *s_afe_iface;
static void *s_afe_data;
static int s_feed_chunksize;
static int s_fetch_chunksize;
static RingbufHandle_t s_ringbuf;
static TaskHandle_t s_feed_task;
static TaskHandle_t s_fetch_task;
static volatile bool s_running;
static afe_wake_cb_t s_wake_cb;
static int64_t s_last_wake_us;
static volatile uint32_t s_feed_frames;
static volatile uint32_t s_fetch_frames;
static int64_t s_stats_us;
static volatile int16_t s_mic_peak;
static volatile int16_t s_ref_peak;
static volatile int32_t s_mic_sum_sq;
static volatile int32_t s_ref_sum_sq;
static volatile uint32_t s_mic_clipped;
static volatile uint32_t s_ref_clipped;
static volatile uint32_t s_feed_count;
static volatile uint32_t s_feed_overruns;
static volatile uint32_t s_feed_max_us;
static volatile uint32_t s_raw_wake_hits;

static void feed_task(void *arg)
{
    (void)arg;
    size_t input_bytes = (size_t)s_feed_chunksize * AFE_WAKE_INPUT_CHANNELS * sizeof(int16_t);
    int16_t *buffer = malloc(input_bytes);
    if (buffer == NULL) {
        ESP_LOGE(TAG, "feed buffer alloc failed");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    esp_codec_dev_handle_t record = get_record_handle();
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = AFE_WAKE_SAMPLE_RATE,
        .bits_per_sample = 16,
        .channel = 4,
        .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0) | ESP_CODEC_DEV_MAKE_CHANNEL_MASK(1),
    };
    esp_err_t err = record != NULL ? esp_codec_dev_open(record, &fs) : ESP_FAIL;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "record open failed: %s", esp_err_to_name(err));
        free(buffer);
        s_running = false;
        vTaskDelete(NULL);
        return;
    }
    err = esp_codec_dev_set_in_channel_gain(
        record, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), AFE_WAKE_MIC_GAIN_DB);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set mic gain failed: %s", esp_err_to_name(err));
    }
    err = esp_codec_dev_set_in_channel_gain(
        record, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(CONFIG_LK_P2_AFE_REF_CHANNEL_MASK),
        AFE_WAKE_REF_GAIN_DB);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set reference gain failed: %s", esp_err_to_name(err));
    }
    ESP_LOGI(TAG,
             "feed task started: chunksize=%d bytes=%u input=%s channels=%d sample_rate=%d "
             "slot0=mic slot1=hardware_reference ref_gain_mask=%d mic_gain_db=%.1f ref_gain_db=%.1f",
             s_feed_chunksize, (unsigned)input_bytes, AFE_WAKE_INPUT_FORMAT,
             AFE_WAKE_INPUT_CHANNELS, AFE_WAKE_SAMPLE_RATE,
             CONFIG_LK_P2_AFE_REF_CHANNEL_MASK, AFE_WAKE_MIC_GAIN_DB, AFE_WAKE_REF_GAIN_DB);

    while (s_running) {
        err = esp_codec_dev_read(record, buffer, input_bytes);
        if (err == ESP_OK) {
            s_feed_frames++;
            uint32_t feed_count = ++s_feed_count;
            int64_t feed_start_us = esp_timer_get_time();
            int32_t mic_sum_sq = 0;
            int32_t ref_sum_sq = 0;
            for (int sample_index = 0; sample_index < s_feed_chunksize; ++sample_index) {
                int16_t mic_sample = buffer[2 * sample_index];
                int16_t ref_sample = buffer[2 * sample_index + 1];
                int mic_abs = abs((int)mic_sample);
                int ref_abs = abs((int)ref_sample);
                mic_sum_sq += mic_sample * mic_sample;
                ref_sum_sq += ref_sample * ref_sample;
                if (mic_abs > s_mic_peak) {
                    s_mic_peak = mic_abs;
                }
                if (ref_abs > s_ref_peak) {
                    s_ref_peak = ref_abs;
                }
                if (mic_abs >= 32760) {
                    ++s_mic_clipped;
                }
                if (ref_abs >= 32760) {
                    ++s_ref_clipped;
                }
            }
            s_mic_sum_sq += mic_sum_sq;
            s_ref_sum_sq += ref_sum_sq;
            s_afe_iface->feed(s_afe_data, buffer);
            uint32_t feed_elapsed_us = (uint32_t)(esp_timer_get_time() - feed_start_us);
            uint32_t feed_budget_us = (uint32_t)s_feed_chunksize * 1000000u / AFE_WAKE_SAMPLE_RATE;
            if (feed_elapsed_us > s_feed_max_us) {
                s_feed_max_us = feed_elapsed_us;
            }
            if (feed_elapsed_us > feed_budget_us) {
                ++s_feed_overruns;
            }
            if ((feed_count % 32) == 0) {
                int32_t mic_rms = (int32_t)sqrtf((float)s_mic_sum_sq / (float)(s_feed_chunksize * 32));
                int32_t ref_rms = (int32_t)sqrtf((float)s_ref_sum_sq / (float)(s_feed_chunksize * 32));
                ESP_LOGI(TAG,
                         "AFE feed stats: mic_peak=%d mic_rms=%d mic_clip=%lu ref_peak=%d ref_rms=%d ref_clip=%lu",
                         (int)s_mic_peak, (int)mic_rms, (unsigned long)s_mic_clipped,
                         (int)s_ref_peak, (int)ref_rms, (unsigned long)s_ref_clipped);
                s_mic_peak = 0;
                s_ref_peak = 0;
                s_mic_sum_sq = 0;
                s_ref_sum_sq = 0;
                s_mic_clipped = 0;
                s_ref_clipped = 0;
            }
            vTaskDelay(1);
        } else {
            ESP_LOGW(TAG, "record read failed: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

    esp_codec_dev_close(record);
    free(buffer);
    ESP_LOGI(TAG, "feed task exited");
    vTaskDelete(NULL);
}

static void push_pcm(const void *data, size_t size)
{
    if (s_ringbuf == NULL || data == NULL || size == 0) {
        return;
    }
    size_t free_size = xRingbufferGetCurFreeSize(s_ringbuf);
    if (free_size < size) {
        size_t dropped = 0;
        size_t need = size - free_size;
        while (dropped < need) {
            size_t item_size = 0;
            void *item = xRingbufferReceiveUpTo(s_ringbuf, &item_size, 0, 4096);
            if (item == NULL) {
                break;
            }
            vRingbufferReturnItem(s_ringbuf, item);
            dropped += item_size;
        }
    }
    xRingbufferSend(s_ringbuf, data, size, 0);
}

static void fetch_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "fetch task started: fetch_chunksize=%d", s_fetch_chunksize);

    while (s_running) {
        afe_fetch_result_t *res = s_afe_iface->fetch(s_afe_data);
        s_fetch_frames++;
        if (esp_timer_get_time() - s_stats_us >= 5000000) {
            ESP_LOGW(TAG,
                     "AFE stats: fetch=%u feed=%u feed_max_us=%lu over_budget=%lu raw_wake=%lu "
                     "mic_peak=%d ref_peak=%d",
                     (unsigned)s_fetch_frames, (unsigned)s_feed_frames,
                     (unsigned long)s_feed_max_us, (unsigned long)s_feed_overruns,
                     (unsigned long)s_raw_wake_hits,
                     (int)s_mic_peak, (int)s_ref_peak);
            s_fetch_frames = 0;
            s_feed_frames = 0;
            s_feed_count = 0;
            s_feed_overruns = 0;
            s_feed_max_us = 0;
            s_raw_wake_hits = 0;
            s_mic_peak = 0;
            s_ref_peak = 0;
            s_mic_sum_sq = 0;
            s_ref_sum_sq = 0;
            s_mic_clipped = 0;
            s_ref_clipped = 0;
            s_stats_us = esp_timer_get_time();
        }
        if (res == NULL || res->ret_value != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        if (res->wakeup_state != 0) {
            ++s_raw_wake_hits;
            ESP_LOGI(TAG, "raw wakeup_state=%d model=%d word=%d",
                     (int)res->wakeup_state, res->wakenet_model_index,
                     res->wake_word_index);
        }
        if (res->wakeup_state == WAKENET_DETECTED) {
            int64_t now = esp_timer_get_time();
            if (s_last_wake_us == 0 || (now - s_last_wake_us) >= (int64_t)AFE_WAKE_COOLDOWN_MS * 1000) {
                s_last_wake_us = now;
                ESP_LOGI(TAG, ">>> WakeWord DETECTED model=%d word=%d <<<",
                         res->wakenet_model_index, res->wake_word_index);
                if (s_wake_cb != NULL) {
                    s_wake_cb(res->wake_word_index, res->wakenet_model_index);
                }
            }
        }
        if (res->data != NULL && res->data_size > 0) {
            push_pcm(res->data, res->data_size);
        }
    }

    ESP_LOGI(TAG, "fetch task exited");
    vTaskDelete(NULL);
}

esp_err_t afe_wake_init(void)
{
    if (s_running) {
        return ESP_OK;
    }
    srmodel_list_t *models = esp_srmodel_init("model");
    if (models == NULL) {
        ESP_LOGE(TAG, "esp_srmodel_init failed: no model partition");
        return ESP_FAIL;
    }
    for (int i = 0; i < models->num; ++i) {
        ESP_LOGI(TAG, "model: %s", models->model_name[i]);
    }

    afe_config_t *cfg = afe_config_init(AFE_WAKE_INPUT_FORMAT, models, AFE_TYPE_FD, AFE_MODE_LOW_COST);
    if (cfg == NULL) {
        ESP_LOGE(TAG, "afe_config_init failed");
        return ESP_FAIL;
    }
    cfg->aec_init = true;
    cfg->aec_mode = AEC_MODE_FD_LOW_COST;
    cfg->aec_filter_length = 4;
    cfg->output_playback_channel = false;
    ESP_LOGI(TAG, "AFE configured for MR input: TDM slot0=mic slot1=hardware reference; "
             "AEC mode=FD_LOW_COST filter=%d", cfg->aec_filter_length);
    ESP_LOGI(TAG, "WakeNet model: %s", cfg->wakenet_model_name != NULL ? cfg->wakenet_model_name : "(none)");
    s_afe_iface = esp_afe_handle_from_config(cfg);
    if (s_afe_iface == NULL) {
        afe_config_free(cfg);
        ESP_LOGE(TAG, "esp_afe_handle_from_config failed");
        return ESP_FAIL;
    }
    s_afe_data = s_afe_iface->create_from_config(cfg);
    afe_config_free(cfg);
    if (s_afe_data == NULL) {
        ESP_LOGE(TAG, "AFE create failed");
        return ESP_FAIL;
    }

    s_feed_chunksize = s_afe_iface->get_feed_chunksize(s_afe_data);
    s_fetch_chunksize = s_afe_iface->get_fetch_chunksize(s_afe_data);
    int feed_channels = s_afe_iface->get_feed_channel_num(s_afe_data);
    ESP_LOGI(TAG, "AFE ready: feed_chunksize=%d channels=%d fetch_chunksize=%d",
             s_feed_chunksize, feed_channels, s_fetch_chunksize);
    ESP_LOGI(TAG, "AFE input diagnostics: format=%s channels=%d sample_rate=%d "
             "source=ES7210_TDM slot0=mic slot1=reference aec=FD_LOW_COST filter=%d",
             AFE_WAKE_INPUT_FORMAT, feed_channels, AFE_WAKE_SAMPLE_RATE,
             cfg->aec_filter_length);
    if (s_feed_chunksize <= 0 || feed_channels != AFE_WAKE_INPUT_CHANNELS) {
        ESP_LOGE(TAG, "AFE geometry mismatch: chunksize=%d channels=%d",
                 s_feed_chunksize, feed_channels);
        s_afe_iface->destroy(s_afe_data);
        s_afe_data = NULL;
        return ESP_FAIL;
    }

    s_ringbuf = xRingbufferCreateWithCaps(AFE_WAKE_RB_SIZE, RINGBUF_TYPE_BYTEBUF,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_ringbuf == NULL) {
        ESP_LOGE(TAG, "ring buffer alloc failed");
        s_afe_iface->destroy(s_afe_data);
        s_afe_data = NULL;
        return ESP_FAIL;
    }

    s_running = true;
    s_stats_us = esp_timer_get_time();
    if (xTaskCreatePinnedToCore(feed_task, "afe_feed", AFE_WAKE_FEED_STACK, NULL, 5, &s_feed_task, 0) != pdPASS ||
        xTaskCreatePinnedToCore(fetch_task, "afe_fetch", AFE_WAKE_FETCH_STACK, NULL, 5, &s_fetch_task, 1) != pdPASS) {
        ESP_LOGE(TAG, "task creation failed");
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void afe_wake_set_callback(afe_wake_cb_t cb)
{
    s_wake_cb = cb;
}

int afe_wake_read_pcm(int16_t *out, size_t max_samples, uint32_t timeout_ms)
{
    if (s_ringbuf == NULL || out == NULL || max_samples == 0) {
        return 0;
    }
    size_t want = max_samples * sizeof(int16_t);
    size_t got = 0;
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (got < want) {
        size_t item_size = 0;
        void *item = xRingbufferReceiveUpTo(s_ringbuf, &item_size, 0, want - got);
        if (item != NULL && item_size > 0) {
            memcpy((uint8_t *)out + got, item, item_size);
            vRingbufferReturnItem(s_ringbuf, item);
            got += item_size;
            continue;
        }
        if (esp_timer_get_time() >= deadline) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return (int)(got / sizeof(int16_t));
}

int afe_wake_get_chunksize(void)
{
    return s_fetch_chunksize;
}

bool afe_wake_is_running(void)
{
    return s_running;
}
