#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*afe_wake_cb_t)(int wake_word_index, int wakenet_model_index);

esp_err_t afe_wake_init(void);
void afe_wake_set_callback(afe_wake_cb_t cb);
int afe_wake_read_pcm(int16_t *out, size_t max_samples, uint32_t timeout_ms);
int afe_wake_get_chunksize(void);
bool afe_wake_is_running(void);

#ifdef __cplusplus
}
#endif
