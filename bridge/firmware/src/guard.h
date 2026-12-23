/*
 * Write lock. Decides whether a frame may go to the bus. Knows nothing about
 * CAN hardware or links; the caller switches the controller to match.
 * Not thread safe: only the control thread uses it.
 */
#ifndef GUARD_H
#define GUARD_H

#include "proto.h"

#define GUARD_MAX_IDS       16
#define GUARD_MAX_PER_ID    100 /* frames per second */
#define GUARD_MAX_TOTAL     200 /* frames per second, all IDs together */
#define GUARD_MAX_ARM_S     300
#define GUARD_KEEPALIVE_MS  2000
#define GUARD_BUS_SILENT_MS 2000

struct guard_id {
    struct allow_entry entry;
    int64_t sent_at[GUARD_MAX_PER_ID]; /* ring with the last entry.per_second send times */
    uint32_t sent;
};

struct guard {
    bool armed;
    int64_t expires_at;
    uint8_t n_ids;
    struct guard_id ids[GUARD_MAX_IDS];
    int64_t total_at[GUARD_MAX_TOTAL];
    uint32_t total;
};

/* Locked, empty list */
void guard_init(struct guard *g);
/* Replaces the whole list. On error the old list stays. Only while locked. */
enum proto_result guard_set_allow(struct guard *g, const struct allow_entry *entries, int n);
/* last_rx_ms: time of the last valid frame from the bus, negative if there was none */
enum proto_result guard_arm(struct guard *g, int64_t now_ms, uint16_t seconds, uint8_t flags,
                            int64_t last_rx_ms);
void guard_lock(struct guard *g);
bool guard_expired(const struct guard *g, int64_t now_ms);
uint32_t guard_remaining_ms(const struct guard *g, int64_t now_ms);
/* RES_OK counts the frame against the limits, so call it once per frame, right before sending */
enum proto_result guard_check_send(struct guard *g, int64_t now_ms, const struct bridge_frame *frame);

#endif
