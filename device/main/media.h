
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

#ifdef CONFIG_LK_POC_SIMULATED_WAKE
void p1_simulated_call_reset(void);
void p1_simulated_call_start(void);
void p1_simulated_call_stop(const char *stage);
#endif

#ifdef __cplusplus
}
#endif
