#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "codec_init.h"
#include "av_render_default.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_enc_default.h"
#include "esp_capture_defaults.h"
#include "esp_capture_sink.h"

#include <string.h>
#include <stdio.h>

#include "media.h"
#include "afe_wake.h"
static const char *TAG = "media";

#define NULL_CHECK(pointer, message) \
    ESP_RETURN_ON_FALSE(pointer != NULL, -1, TAG, message)

typedef enum {
    P1_STATE_SILENT = 0,
    P1_STATE_LIVE = 1,
} p1_capture_state_t;

typedef struct {
    esp_capture_audio_src_if_t base;
    esp_capture_sink_handle_t capturer_handle;
    volatile p1_capture_state_t state;
    uint32_t silent_frames;
} capture_system_t;

typedef struct {
    audio_render_handle_t audio_renderer;
    av_render_handle_t av_renderer_handle;
} renderer_system_t;

static capture_system_t capturer_system;
static renderer_system_t renderer_system;

static esp_capture_err_t p1_source_open(esp_capture_audio_src_if_t *src)
{
    (void)src;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_get_support_codecs(esp_capture_audio_src_if_t *src,
                                                      const esp_capture_format_id_t **codecs,
                                                      uint8_t *num)
{
    (void)src;
    static esp_capture_format_id_t support_codecs[] = {ESP_CAPTURE_FMT_ID_PCM};
    *codecs = support_codecs;
    *num = 1;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_set_fixed_caps(esp_capture_audio_src_if_t *src,
                                                  const esp_capture_audio_info_t *fixed_caps)
{
    (void)src;
    (void)fixed_caps;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_negotiate_caps(esp_capture_audio_src_if_t *src,
                                                  esp_capture_audio_info_t *in_caps,
                                                  esp_capture_audio_info_t *out_caps)
{
    (void)src;
    if (in_caps == NULL || out_caps == NULL || in_caps->format_id != ESP_CAPTURE_FMT_ID_PCM) {
        return ESP_CAPTURE_ERR_NOT_SUPPORTED;
    }
    out_caps->sample_rate = 16000;
    out_caps->channel = 1;
    out_caps->bits_per_sample = 16;
    out_caps->format_id = ESP_CAPTURE_FMT_ID_PCM;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_start(esp_capture_audio_src_if_t *src)
{
    (void)src;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_read_frame(esp_capture_audio_src_if_t *src,
                                              esp_capture_stream_frame_t *frame)
{
    capture_system_t *system = (capture_system_t *)src;
    if (system->state != P1_STATE_LIVE) {
        memset(frame->data, 0, frame->size);
        system->silent_frames++;
        if ((system->silent_frames % 500) == 0) {
            ESP_LOGI(TAG, "[P2] silent hot track frames=%u bytes_per_frame=%u",
                     (unsigned)system->silent_frames, (unsigned)frame->size);
        }
        return ESP_CAPTURE_ERR_OK;
    }
    int samples = afe_wake_read_pcm((int16_t *)frame->data, frame->size / sizeof(int16_t), 60);
    size_t got_bytes = (size_t)samples * sizeof(int16_t);
    if (got_bytes < frame->size) {
        memset((uint8_t *)frame->data + got_bytes, 0, frame->size - got_bytes);
    }
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_stop(esp_capture_audio_src_if_t *src)
{
    (void)src;
    return ESP_CAPTURE_ERR_OK;
}

static esp_capture_err_t p1_source_close(esp_capture_audio_src_if_t *src)
{
    (void)src;
    return ESP_CAPTURE_ERR_OK;
}

static int build_capturer_system(void)
{
    capturer_system.base.open = p1_source_open;
    capturer_system.base.get_support_codecs = p1_source_get_support_codecs;
    capturer_system.base.set_fixed_caps = p1_source_set_fixed_caps;
    capturer_system.base.negotiate_caps = p1_source_negotiate_caps;
    capturer_system.base.start = p1_source_start;
    capturer_system.base.read_frame = p1_source_read_frame;
    capturer_system.base.stop = p1_source_stop;
    capturer_system.base.close = p1_source_close;
    capturer_system.state = P1_STATE_SILENT;

    esp_capture_cfg_t cfg = {
        .sync_mode = ESP_CAPTURE_SYNC_MODE_AUDIO,
        .audio_src = &capturer_system.base
    };
    esp_capture_open(&cfg, &capturer_system.capturer_handle);
    NULL_CHECK(capturer_system.capturer_handle, "Failed to open capture system");
    return 0;
}

static int build_renderer_system(void)
{
    esp_codec_dev_handle_t render_device = get_playback_handle();
    NULL_CHECK(render_device, "Failed to get render device handle");

    i2s_render_cfg_t i2s_cfg = {
        .play_handle = render_device
    };
    renderer_system.audio_renderer = av_render_alloc_i2s_render(&i2s_cfg);
    NULL_CHECK(renderer_system.audio_renderer, "Failed to create I2S renderer");

    esp_codec_dev_set_out_vol(i2s_cfg.play_handle, CONFIG_LK_EXAMPLE_SPEAKER_VOLUME);

    av_render_cfg_t render_cfg = {
        .audio_render = renderer_system.audio_renderer,
        .audio_raw_fifo_size = 8 * 4096,
        .audio_render_fifo_size = 100 * 1024,
        .allow_drop_data = false,
    };
    renderer_system.av_renderer_handle = av_render_open(&render_cfg);
    NULL_CHECK(renderer_system.av_renderer_handle, "Failed to create AV renderer");

    av_render_audio_frame_info_t frame_info = {
        .sample_rate = 16000,
        .channel = 2,
        .bits_per_sample = 16,
    };
    av_render_set_fixed_frame_info(renderer_system.av_renderer_handle, &frame_info);

    return 0;
}

int media_init(void)
{
    esp_audio_enc_register_default();
    esp_audio_dec_register_default();

    build_capturer_system();
    build_renderer_system();
    return 0;
}

esp_capture_handle_t media_get_capturer(void)
{
    return capturer_system.capturer_handle;
}

void p1_media_set_live(void)
{
    if (capturer_system.state == P1_STATE_LIVE) {
        return;
    }
    capturer_system.state = P1_STATE_LIVE;
    ESP_LOGI(TAG, "[P1] capturer state SILENT -> LIVE");
}

void p1_media_set_silent(void)
{
    if (capturer_system.state == P1_STATE_SILENT) {
        return;
    }
    capturer_system.state = P1_STATE_SILENT;
    ESP_LOGI(TAG, "[P1] capturer state -> SILENT");
}

av_render_handle_t media_get_renderer(void)
{
    return renderer_system.av_renderer_handle;
}

