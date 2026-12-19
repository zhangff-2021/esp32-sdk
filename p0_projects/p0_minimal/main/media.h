
#pragma once

#include "esp_capture.h"
#include "av_render.h"

#ifdef __cplusplus
extern "C" {
#endif

int media_init(void);

esp_capture_handle_t media_get_capturer(void);

void p1_media_set_live(void);

void p1_media_set_silent(void);

av_render_handle_t media_get_renderer(void);

#ifdef __cplusplus
}
#endif
