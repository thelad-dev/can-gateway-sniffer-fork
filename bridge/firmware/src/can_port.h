/* The CAN controller, real (can_port.c) or simulated (can_port_sim.c) */
#ifndef CAN_PORT_H
#define CAN_PORT_H

#include "proto.h"

struct can_port_status {
    uint8_t bus; /* 0 active, 1 warning, 2 passive, 3 bus off, 4 stopped */
    uint8_t tec;
    uint8_t rec;
    uint32_t overruns;
};

/* Installs the receive filters. The controller stays off the bus. */
int can_port_init(void);
/* Listen-only or normal mode. On error the controller is off the bus. Aborts pending frames. */
int can_port_set_writable(bool writable);
/* Does not block. -EBUSY if an earlier frame does not get onto the bus. The result comes with bridge_can_tx_done(). */
int can_port_send(const struct bridge_frame *frame);
void can_port_get_status(struct can_port_status *status);
uint32_t can_port_bitrate(void);
bool can_port_simulated(void);

#endif
