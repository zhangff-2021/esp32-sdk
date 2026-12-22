#pragma once

#include <stdbool.h>

#include "p2_media_config.h"

#ifdef __cplusplus
extern "C" {
#endif

bool p2_handshake_fetch_media(p2_media_config_t *output);
bool p2_handshake_fetch_media_with_request(p2_media_config_t *output,
                                           const char *request_id,
                                           const char *trace_id);

#ifdef __cplusplus
}
#endif
