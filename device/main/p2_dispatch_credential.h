#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED = 0,
    P2_DISPATCH_CREDENTIAL_KIND_ADMIN,
} p2_dispatch_credential_kind_t;

bool p2_dispatch_credential_is_configured(void);

bool p2_dispatch_credential_allows(p2_dispatch_credential_kind_t credential_kind,
                                   const char *room,
                                   const char *agent);

void p2_dispatch_credential_log_summary(const char *stage,
                                        const char *dispatch_id,
                                        const char *trace_id,
                                        const char *result_code,
                                        unsigned long elapsed_ms);

#ifdef __cplusplus
}
#endif
