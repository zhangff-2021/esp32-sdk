
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void join_room();
void leave_room();
void log_memory_info(const char *stage);
void handle_ready_timeout(void);

#ifdef __cplusplus
}
#endif
