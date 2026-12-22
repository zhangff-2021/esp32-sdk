#include "p2_wake_dedupe.h"

#include <stdio.h>
#include <string.h>

#ifndef CONFIG_LK_P2_WAKE_DEDUPE_WINDOW_MS
#define CONFIG_LK_P2_WAKE_DEDUPE_WINDOW_MS 60000
#endif

#ifndef CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES
#define CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES 8
#endif

#define P2_WAKE_DEDUPE_WINDOW_MS ((uint32_t)CONFIG_LK_P2_WAKE_DEDUPE_WINDOW_MS)
#define P2_WAKE_DEDUPE_MAX_ENTRIES ((size_t)CONFIG_LK_P2_WAKE_DEDUPE_MAX_ENTRIES)

static void copy_field(char *destination, size_t destination_size, const char *value)
{
    snprintf(destination, destination_size, "%s", value != NULL ? value : "");
}

static bool field_set(const char *value)
{
    return value != NULL && value[0] != '\0';
}

static bool key_matches(const p2_wake_dedupe_entry_t *entry,
                        const char *device_id,
                        const char *wake_id,
                        const char *room)
{
    return entry != NULL && field_set(device_id) && field_set(wake_id) &&
           field_set(room) &&
           strcmp(entry->device_id, device_id) == 0 &&
           strcmp(entry->wake_id, wake_id) == 0 &&
           strcmp(entry->room, room) == 0;
}

void p2_wake_dedupe_init(p2_wake_dedupe_t *dedupe)
{
    if (dedupe != NULL) {
        p2_wake_dedupe_clear(dedupe);
    }
}

void p2_wake_dedupe_clear(p2_wake_dedupe_t *dedupe)
{
    if (dedupe == NULL) {
        return;
    }
    memset(dedupe, 0, sizeof(*dedupe));
}

void p2_wake_dedupe_cleanup(p2_wake_dedupe_t *dedupe, uint32_t now_ms)
{
    if (dedupe == NULL || dedupe->count == 0) {
        return;
    }
    size_t kept = 0;
    for (size_t index = 0; index < dedupe->count; ++index) {
        p2_wake_dedupe_entry_t *entry = &dedupe->entries[index];
        if (now_ms < entry->created_ms + P2_WAKE_DEDUPE_WINDOW_MS) {
            dedupe->entries[kept++] = *entry;
        }
    }
    dedupe->count = kept;
}

p2_wake_dedupe_result_t p2_wake_dedupe_begin(p2_wake_dedupe_t *dedupe,
                                             const char *device_id,
                                             const char *wake_id,
                                             const char *room,
                                             uint32_t now_ms,
                                             char *dispatch_id_out,
                                             size_t dispatch_id_out_size,
                                             char *job_id_out,
                                             size_t job_id_out_size)
{
    if (dedupe == NULL || !field_set(device_id) || !field_set(wake_id) ||
        !field_set(room)) {
        return P2_WAKE_DEDUPE_RESULT_NEW;
    }
    p2_wake_dedupe_cleanup(dedupe, now_ms);
    for (size_t index = 0; index < dedupe->count; ++index) {
        p2_wake_dedupe_entry_t *entry = &dedupe->entries[index];
        if (key_matches(entry, device_id, wake_id, room)) {
            dedupe->duplicate_wake++;
            dedupe->dedupe_hit++;
            if (dispatch_id_out != NULL && dispatch_id_out_size > 0) {
                copy_field(dispatch_id_out, dispatch_id_out_size, entry->dispatch_id);
            }
            if (job_id_out != NULL && job_id_out_size > 0) {
                copy_field(job_id_out, job_id_out_size, entry->job_id);
            }
            return P2_WAKE_DEDUPE_RESULT_DUPLICATE;
        }
    }
    if (P2_WAKE_DEDUPE_MAX_ENTRIES == 0) {
        return P2_WAKE_DEDUPE_RESULT_NEW;
    }
    if (dedupe->count >= P2_WAKE_DEDUPE_MAX_ENTRIES) {
        memmove(&dedupe->entries[0], &dedupe->entries[1],
                (P2_WAKE_DEDUPE_MAX_ENTRIES - 1) * sizeof(dedupe->entries[0]));
        dedupe->count = P2_WAKE_DEDUPE_MAX_ENTRIES - 1;
        dedupe->overflow++;
    }
    p2_wake_dedupe_entry_t *entry = &dedupe->entries[dedupe->count++];
    memset(entry, 0, sizeof(*entry));
    copy_field(entry->device_id, sizeof(entry->device_id), device_id);
    copy_field(entry->wake_id, sizeof(entry->wake_id), wake_id);
    copy_field(entry->room, sizeof(entry->room), room);
    entry->created_ms = now_ms;
    return P2_WAKE_DEDUPE_RESULT_NEW;
}

bool p2_wake_dedupe_complete(p2_wake_dedupe_t *dedupe,
                             const char *device_id,
                             const char *wake_id,
                             const char *room,
                             const char *dispatch_id,
                             const char *job_id)
{
    if (dedupe == NULL) {
        return false;
    }
    for (size_t index = 0; index < dedupe->count; ++index) {
        p2_wake_dedupe_entry_t *entry = &dedupe->entries[index];
        if (key_matches(entry, device_id, wake_id, room)) {
            copy_field(entry->dispatch_id, sizeof(entry->dispatch_id), dispatch_id);
            copy_field(entry->job_id, sizeof(entry->job_id), job_id);
            return true;
        }
    }
    return false;
}

const char *p2_wake_dedupe_result_name(p2_wake_dedupe_result_t result)
{
    return result == P2_WAKE_DEDUPE_RESULT_DUPLICATE ? "DUPLICATE" : "NEW";
}
