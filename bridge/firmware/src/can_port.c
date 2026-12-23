#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/can.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "bridge.h"
#include "can_port.h"

LOG_MODULE_REGISTER(can_port, LOG_LEVEL_INF);

BUILD_ASSERT(CAN_STATE_ERROR_ACTIVE == 0 && CAN_STATE_ERROR_WARNING == 1 &&
             CAN_STATE_ERROR_PASSIVE == 2 && CAN_STATE_BUS_OFF == 3 && CAN_STATE_STOPPED == 4,
             "the protocol uses the state numbers of Zephyr");

static const struct device *const can = DEVICE_DT_GET(DT_CHOSEN(zephyr_canbus));

#define TX_STUCK_US 100000

/* Frames handed to the controller, kept for the echo */
static struct bridge_frame tx_frames[CONFIG_CAN_MCP251XFD_MAX_TX_QUEUE];
static atomic_t tx_used;

static struct can_state_change_callback state_change;
static uint32_t overruns_before; /* the driver starts at 0 after each mode change */

static uint64_t now_us(void)
{
    return k_ticks_to_us_floor64(k_uptime_ticks());
}

static void on_rx(const struct device *dev, struct can_frame *in, void *user_data)
{
    struct bridge_frame frame = {
        .time_us = now_us(),
        .id = in->id,
        .info = in->dlc | ((in->flags & CAN_FRAME_IDE) ? FRAME_EXT : 0) |
                ((in->flags & CAN_FRAME_RTR) ? FRAME_RTR : 0),
    };

    memcpy(frame.data, in->data, sizeof(frame.data));
    bridge_can_rx(&frame);
}

static void on_tx_done(const struct device *dev, int error, void *user_data)
{
    int slot = POINTER_TO_INT(user_data);
    struct bridge_frame frame = tx_frames[slot];

    atomic_clear_bit(&tx_used, slot);
    frame.time_us = now_us();
    bridge_can_tx_done(&frame, error);
}

static void on_state_change(const struct device *dev, struct can_state_change_callback *callback,
                            enum can_state state, struct can_bus_err_cnt errors)
{
    if (state == CAN_STATE_BUS_OFF) {
        bridge_can_bus_off();
    }
}

int can_port_init(void)
{
    const struct can_filter standard = {.flags = 0};
    const struct can_filter extended = {.flags = CAN_FILTER_IDE};
    int ret;

    if (!device_is_ready(can)) {
        LOG_ERR("CAN controller does not answer");
        return -ENODEV;
    }
    ret = can_add_rx_filter(can, on_rx, NULL, &standard);
    if (ret >= 0) {
        ret = can_add_rx_filter(can, on_rx, NULL, &extended);
    }
    if (ret >= 0) {
        can_init_state_change_callback(&state_change, on_state_change);
        ret = can_add_state_change_callback(can, &state_change);
    }
    return ret < 0 ? ret : 0;
}

int can_port_set_writable(bool writable)
{
    int ret;

    if (!device_is_ready(can)) {
        return -ENODEV;
    }
    /* Aborts frames that are still waiting for the bus */
    ret = can_stop(can);
    if (ret == 0 || ret == -EALREADY) {
        ret = can_set_mode(can, writable ? CAN_MODE_NORMAL : CAN_MODE_LISTENONLY);
    }
    if (ret == 0) {
        overruns_before += can_stats_get_rx_overruns(can);
        ret = can_start(can);
    }
    if (ret < 0) {
        LOG_ERR("Mode change failed (%d)", ret);
        (void)can_stop(can);
    }
    return ret;
}

int can_port_send(const struct bridge_frame *in)
{
    struct can_frame frame = {
        .id = in->id,
        .dlc = in->info & FRAME_LEN_MASK,
        .flags = ((in->info & FRAME_EXT) ? CAN_FRAME_IDE : 0) |
                 ((in->info & FRAME_RTR) ? CAN_FRAME_RTR : 0),
    };
    uint64_t now = now_us();
    int slot = 0;
    int ret;

    /* Nobody acknowledges: do not pile up frames that would go out as a burst later */
    for (int i = 0; i < ARRAY_SIZE(tx_frames); i++) {
        if (atomic_test_bit(&tx_used, i) && now - tx_frames[i].time_us > TX_STUCK_US) {
            return -EBUSY;
        }
    }
    while (slot < ARRAY_SIZE(tx_frames) && atomic_test_and_set_bit(&tx_used, slot)) {
        slot++;
    }
    if (slot == ARRAY_SIZE(tx_frames)) {
        return -EAGAIN;
    }
    tx_frames[slot] = *in;
    tx_frames[slot].time_us = now;
    memcpy(frame.data, in->data, sizeof(in->data));
    ret = can_send(can, &frame, K_NO_WAIT, on_tx_done, INT_TO_POINTER(slot));
    if (ret < 0) {
        atomic_clear_bit(&tx_used, slot);
    }
    return ret;
}

void can_port_get_status(struct can_port_status *status)
{
    enum can_state state = CAN_STATE_STOPPED;
    struct can_bus_err_cnt errors = {0};

    memset(status, 0, sizeof(*status));
    if (device_is_ready(can)) {
        if (can_get_state(can, &state, &errors) < 0) {
            state = CAN_STATE_STOPPED;
        }
        status->overruns = overruns_before + can_stats_get_rx_overruns(can);
    }
    status->bus = state;
    status->tec = errors.tx_err_cnt;
    status->rec = errors.rx_err_cnt;
}

uint32_t can_port_bitrate(void)
{
    return CONFIG_CAN_DEFAULT_BITRATE;
}

bool can_port_simulated(void)
{
    return false;
}
