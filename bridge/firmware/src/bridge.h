/* Connects the CAN port, the write lock and the links */
#ifndef BRIDGE_H
#define BRIDGE_H

#include "proto.h"

struct link {
    const char *name;
    /* Sends one message, may block. Returns 0 or a negative error. */
    int (*send)(const uint8_t *msg, size_t len);
    /* Longest message the link can carry right now */
    size_t (*max_len)(void);
};

/* Puts the controller into listen-only mode and starts the threads */
void bridge_start(void);

/* Called by the links, also from interrupts */
void bridge_link_rx(const struct link *link, const uint8_t *msg, size_t len);
void bridge_link_down(const struct link *link);

/* Called by the CAN port, also from interrupts */
void bridge_can_rx(const struct bridge_frame *frame);
void bridge_can_tx_done(const struct bridge_frame *frame, int error);
void bridge_can_bus_off(void);

/* USB CDC ACM or the pseudo terminal of the simulator */
int link_uart_start(void);
int link_ble_start(void);

#endif
