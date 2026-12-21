
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void join_room();
void leave_room();
void log_memory_info(const char *stage);
void handle_ready_timeout(void);
void handle_wake_detected(int wake_word_index, int wakenet_model_index);
void logMemoryAndStacks(const char *stage);
void p2_monitor_task(void *arg);

#ifdef __cplusplus
}
#endif
