#include "p2_dispatch_credential.h"

#include <stdio.h>
#include <string.h>

#define P2_DISPATCH_ALLOWED_ROOM "room-a"
#define P2_DISPATCH_ALLOWED_AGENT "frontdesk"

#if defined(CONFIG_LK_P2_DIRECT_DISPATCH) && defined(CONFIG_LK_P2_DISPATCH_CREDENTIAL_TOKEN)
#define P2_DISPATCH_CREDENTIAL_CONFIGURED 1
#else
#define P2_DISPATCH_CREDENTIAL_CONFIGURED 0
#endif

bool p2_dispatch_credential_is_configured(void)
{
    return P2_DISPATCH_CREDENTIAL_CONFIGURED != 0;
}

bool p2_dispatch_credential_allows(p2_dispatch_credential_kind_t credential_kind,
                                   const char *room,
                                   const char *agent)
{
    if (credential_kind == P2_DISPATCH_CREDENTIAL_KIND_ADMIN) {
        return false;
    }
    if (!p2_dispatch_credential_is_configured()) {
        return false;
    }
    if (credential_kind != P2_DISPATCH_CREDENTIAL_KIND_RESTRICTED) {
        return false;
    }
    if (room == NULL || agent == NULL || room[0] == '\0' || agent[0] == '\0') {
        return false;
    }
    return strcmp(room, P2_DISPATCH_ALLOWED_ROOM) == 0 &&
           strcmp(agent, P2_DISPATCH_ALLOWED_AGENT) == 0;
}

void p2_dispatch_credential_log_summary(const char *stage,
                                        const char *dispatch_id,
                                        const char *trace_id,
                                        const char *result_code,
                                        unsigned long elapsed_ms)
{
    printf("[P2][DISPATCH] stage=%s dispatch_id=%s trace_id=%s result_code=%s elapsed_ms=%lu\n",
           stage == NULL ? "" : stage,
           dispatch_id == NULL ? "" : dispatch_id,
           trace_id == NULL ? "" : trace_id,
           result_code == NULL ? "" : result_code,
           elapsed_ms);
}
