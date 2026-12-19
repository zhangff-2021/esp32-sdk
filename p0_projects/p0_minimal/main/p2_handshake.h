#pragma once

#include <stdbool.h>

#include "p2_media_config.h"

#ifdef __cplusplus
extern "C" {
#endif

bool p2_handshake_fetch_media(p2_media_config_t *output);

#ifdef __cplusplus
}
#endif
