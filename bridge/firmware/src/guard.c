#include "guard.h"

#include <string.h>

#define WINDOW_MS 1000

void guard_init(struct guard *g)
{
    memset(g, 0, sizeof(*g));
}

enum proto_result guard_set_allow(struct guard *g, const struct allow_entry *entries, int n)
{
    if (g->armed) {
        return RES_LOCK_FIRST;
    }
    if (n < 0 || n > GUARD_MAX_IDS) {
        return RES_INVALID;
    }
    for (int i = 0; i < n; i++) {
        if (!proto_id_valid(entries[i].id) || entries[i].per_second == 0 ||
            entries[i].per_second > GUARD_MAX_PER_ID) {
            return RES_INVALID;
        }
        for (int k = 0; k < i; k++) {
            if (entries[k].id == entries[i].id) {
                return RES_INVALID;
            }
        }
    }
    memset(g->ids, 0, sizeof(g->ids));
    for (int i = 0; i < n; i++) {
        g->ids[i].entry = entries[i];
    }
    g->n_ids = n;
    return RES_OK;
}

enum proto_result guard_arm(struct guard *g, int64_t now_ms, uint16_t seconds, uint8_t flags,
                            int64_t last_rx_ms)
{
    if (seconds == 0 || seconds > GUARD_MAX_ARM_S || (flags & ~ARM_FLAG_SILENT_BUS) != 0) {
        return RES_INVALID;
    }
    if (g->n_ids == 0) {
        return RES_LIST_EMPTY;
    }
    if ((flags & ARM_FLAG_SILENT_BUS) == 0 &&
        (last_rx_ms < 0 || now_ms - last_rx_ms > GUARD_BUS_SILENT_MS)) {
        return RES_BUS_SILENT;
    }
    g->armed = true;
    g->expires_at = now_ms + seconds * 1000;
    return RES_OK;
}

void guard_lock(struct guard *g)
{
    g->armed = false;
}

bool guard_expired(const struct guard *g, int64_t now_ms)
{
    return g->armed && now_ms >= g->expires_at;
}

uint32_t guard_remaining_ms(const struct guard *g, int64_t now_ms)
{
    return g->armed && now_ms < g->expires_at ? g->expires_at - now_ms : 0;
}

/* True if fewer than limit frames were sent within the last second */
static bool below_limit(const int64_t *ring, uint32_t limit, uint32_t sent, int64_t now_ms)
{
    return sent < limit || now_ms - ring[sent % limit] >= WINDOW_MS;
}

enum proto_result guard_check_send(struct guard *g, int64_t now_ms, const struct bridge_frame *frame)
{
    uint32_t id = frame->id | ((frame->info & FRAME_EXT) ? ID_EXT : 0);
    struct guard_id *slot = NULL;

    if (!g->armed || now_ms >= g->expires_at) {
        return RES_LOCKED;
    }
    for (int i = 0; i < g->n_ids; i++) {
        if (g->ids[i].entry.id == id) {
            slot = &g->ids[i];
        }
    }
    if (slot == NULL) {
        return RES_ID_NOT_ALLOWED;
    }
    if (!below_limit(slot->sent_at, slot->entry.per_second, slot->sent, now_ms) ||
        !below_limit(g->total_at, GUARD_MAX_TOTAL, g->total, now_ms)) {
        return RES_RATE;
    }
    slot->sent_at[slot->sent++ % slot->entry.per_second] = now_ms;
    g->total_at[g->total++ % GUARD_MAX_TOTAL] = now_ms;
    return RES_OK;
}
