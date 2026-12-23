/*
 * Bus made up on the host. The IDs and values mean nothing and belong to no
 * vehicle. The portal shows such a device as a simulation.
 */
#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <cmdline.h>
#include <posix_native_task.h>

#include "bridge.h"
#include "can_port.h"

static bool running;
static bool writable;
static int extra_load; /* additional frames per second */
static bool silent;

static uint64_t now_us(void)
{
    return k_ticks_to_us_floor64(k_uptime_ticks());
}

static void add_options(void)
{
    static struct args_struct_t options[] = {
        {.option = "load", .name = "frames", .type = 'i', .dest = &extra_load,
         .descript = "Additional frames per second on the simulated bus"},
        {.is_switch = true, .option = "silent", .type = 'b', .dest = &silent,
         .descript = "No traffic on the simulated bus"},
        ARG_TABLE_ENDMARKER,
    };

    native_add_command_line_opts(options);
}
NATIVE_TASK(add_options, PRE_BOOT_1, 10);

static void receive(uint32_t id, uint8_t info, const uint8_t *data)
{
    struct bridge_frame frame = {.time_us = now_us(), .id = id, .info = info};

    memcpy(frame.data, data, info & FRAME_LEN_MASK);
    if (running) {
        bridge_can_rx(&frame);
    }
}

static void traffic(void *p1, void *p2, void *p3)
{
    uint32_t extra = 0;

    if (extra_load == INT32_MAX) { /* option not given */
        extra_load = 0;
    }
    for (uint32_t ms = 0;; ms += 10) {
        uint8_t data[8] = {0};

        k_sleep(K_TIMEOUT_ABS_MS(ms));
        if (silent) {
            continue;
        }
        /* Counter and a slow ramp */
        data[0] = ms / 10;
        sys_put_le16(ms % 20000 < 10000 ? ms % 10000 : 10000 - ms % 10000, &data[2]);
        receive(0x100, 8, data);
        if (ms % 100 == 0) {
            /* Temperature-like value in 0.1 steps, one bit that toggles every 3 s */
            memset(data, 0, sizeof(data));
            sys_put_be16(200 + (ms / 1000) % 50, &data[0]);
            data[3] = (ms / 3000) & 1;
            receive(0x210, 4, data);
        }
        if (ms % 500 == 0) {
            memset(data, 0x55, sizeof(data));
            data[7] = ms / 500;
            receive(0x1ABCDE01, 8 | FRAME_EXT, data);
        }
        if (ms % 1000 == 0) {
            receive(0x3F0, 2, (const uint8_t[]){0x01, 0x00});
        }
        for (int i = 0; i < extra_load / 100; i++) {
            sys_put_le32(extra++, data);
            receive(0x600 + i % 32, 8, data);
        }
    }
}
K_THREAD_DEFINE(sim_traffic, 2048, traffic, NULL, NULL, NULL, 2, 0, 0);

int can_port_init(void)
{
    return 0;
}

int can_port_set_writable(bool on)
{
    writable = on;
    running = true;
    return 0;
}

int can_port_send(const struct bridge_frame *in)
{
    struct bridge_frame frame = *in;

    if (!writable) {
        return -ENETDOWN;
    }
    frame.time_us = now_us();
    bridge_can_tx_done(&frame, 0);
    return 0;
}

void can_port_get_status(struct can_port_status *status)
{
    memset(status, 0, sizeof(*status));
    status->bus = running ? 0 : 4;
}

uint32_t can_port_bitrate(void)
{
    return 500000;
}

bool can_port_simulated(void)
{
    return true;
}
