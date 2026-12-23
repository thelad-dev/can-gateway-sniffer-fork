/*
 * The bridge with a fake CAN controller and fake links: does the controller
 * really leave normal mode in every case in which the lock promises it?
 */
#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include "bridge.h"
#include "can_port.h"
#include "guard.h"

/* ------------------------------------------------------ CAN controller -- */

static bool port_writable;
static int port_error;
static int port_send_error;
static int port_sent;

int can_port_init(void)
{
    return 0;
}

int can_port_set_writable(bool writable)
{
    port_writable = writable && port_error == 0;
    return port_error;
}

int can_port_send(const struct bridge_frame *frame)
{
    zassert_true(port_writable, "frame sent in listen-only mode");
    if (port_send_error != 0) {
        return port_send_error;
    }
    port_sent++;
    bridge_can_tx_done(frame, 0);
    return 0;
}

void can_port_get_status(struct can_port_status *status)
{
    *status = (struct can_port_status){0};
}

uint32_t can_port_bitrate(void)
{
    return 500000;
}

bool can_port_simulated(void)
{
    return true;
}

/* --------------------------------------------------------------- links -- */

struct seen {
    uint8_t code; /* of the last RESULT */
    int results;
    struct proto_status status;
    uint32_t frames;
    uint32_t sent_before;
    uint32_t dropped;
};

static struct seen seen_a, seen_b;
static K_SEM_DEFINE(gate, 1, 1); /* taken: link A blocks */

static void note(struct seen *seen, const uint8_t *msg, size_t len)
{
    switch (msg[1]) {
    case MSG_RESULT:
        seen->code = msg[7];
        seen->results++;
        break;
    case MSG_STATUS:
        seen->status.state = msg[4];
        seen->status.reason = msg[5];
        seen->status.n_allow = msg[9];
        seen->status.sent = sys_get_le32(&msg[18]);
        seen->status.dropped = sys_get_le32(&msg[22]);
        break;
    case MSG_FRAMES:
        seen->sent_before = sys_get_le32(&msg[12]);
        seen->dropped = sys_get_le32(&msg[16]);
        for (size_t pos = 20; pos < len; pos += 5 + (msg[pos] & FRAME_LEN_MASK)) {
            seen->frames++;
        }
        break;
    }
}

static int send_a(const uint8_t *msg, size_t len)
{
    k_sem_take(&gate, K_FOREVER);
    note(&seen_a, msg, len);
    k_sem_give(&gate);
    return 0;
}

static int send_b(const uint8_t *msg, size_t len)
{
    note(&seen_b, msg, len);
    return 0;
}

static size_t max_len(void)
{
    return PROTO_MAX_MSG;
}

static const struct link link_a = {.name = "A", .send = send_a, .max_len = max_len};
static const struct link link_b = {.name = "B", .send = send_b, .max_len = max_len};

static void command(const struct link *link, uint8_t type, const void *payload, size_t len)
{
    uint8_t msg[PROTO_MAX_MSG] = {PROTO_VERSION, type};

    memcpy(msg + PROTO_HDR_LEN, payload, len);
    bridge_link_rx(link, msg, PROTO_HDR_LEN + len);
    k_msleep(30);
}

static void frame_from_bus(uint32_t id)
{
    const struct bridge_frame frame = {.id = id, .info = 1};

    bridge_can_rx(&frame);
}

static void write_enable(uint8_t seconds)
{
    const uint8_t allow[] = {0x23, 0x01, 0, 0, 10, 0};
    const uint8_t arm[] = {seconds, 0, 0};

    command(&link_a, MSG_HELLO, NULL, 0);
    frame_from_bus(0x100);
    command(&link_a, MSG_ALLOW, allow, sizeof(allow));
    zassert_equal(seen_a.code, RES_OK);
    command(&link_a, MSG_ARM, arm, sizeof(arm));
    zassert_equal(seen_a.code, RES_OK);
    zassert_true(port_writable);
}

static void send_frame(void)
{
    const uint8_t frame[] = {1, 0x23, 0x01, 0, 0, 0xff};

    command(&link_a, MSG_SEND, frame, sizeof(frame));
}

/* Waits while the portal on link A stays alive */
static void wait_alive(int ms)
{
    for (; ms > 0; ms -= 500) {
        command(&link_a, MSG_KEEPALIVE, NULL, 0);
        k_msleep(470);
    }
}

static void before(void *fixture)
{
    static bool started;

    port_error = 0;
    if (!started) {
        started = true;
        bridge_start();
    }
    bridge_link_down(&link_a);
    bridge_link_down(&link_b);
    k_msleep(1200); /* also lets the rate limit and a fault pass */
    memset(&seen_a, 0, sizeof(seen_a));
    memset(&seen_b, 0, sizeof(seen_b));
    port_sent = 0;
    port_send_error = 0;
    zassert_false(port_writable);
}

/* --------------------------------------------------------------- tests -- */

ZTEST(bridge, test_write_and_lock)
{
    write_enable(60);
    send_frame();
    zassert_equal(seen_a.code, RES_OK);
    zassert_equal(port_sent, 1);
    command(&link_a, MSG_LOCK, NULL, 0);
    zassert_false(port_writable);
    send_frame();
    zassert_equal(seen_a.code, RES_LOCKED);
    zassert_equal(port_sent, 1);
}

/* The telemetry thread hangs in the link for good, the lock has to work anyway */
ZTEST(bridge, test_blocked_link_expiry)
{
    write_enable(1);
    k_sem_take(&gate, K_FOREVER);
    for (int i = 0; i < 1000; i++) {
        frame_from_bus(i);
    }
    zassert_true(port_writable);
    wait_alive(1500);
    zassert_false(port_writable);
    k_sem_give(&gate);
    k_msleep(300);

    /* One frame came in write_enable(), all of them are delivered or counted */
    zassert_equal(seen_a.status.reason, LOCK_EXPIRED);
    zassert_true(seen_a.status.dropped > 0);
    zassert_equal(seen_a.frames, seen_a.status.sent);
    zassert_equal(seen_a.frames + seen_a.status.dropped, 1001);
}

ZTEST(bridge, test_no_keepalive)
{
    write_enable(60);
    wait_alive(3000);
    zassert_true(port_writable);
    k_msleep(GUARD_KEEPALIVE_MS + 50);
    zassert_false(port_writable);
}

ZTEST(bridge, test_link_down)
{
    write_enable(60);
    bridge_link_down(&link_b);
    k_msleep(30);
    zassert_true(port_writable, "the other link does not matter");
    bridge_link_down(&link_a);
    k_msleep(30);
    zassert_false(port_writable);
    command(&link_a, MSG_HELLO, NULL, 0);
    zassert_equal(seen_a.status.n_allow, 0);
    zassert_equal(seen_a.status.reason, LOCK_LINK_LOST);
}

ZTEST(bridge, test_bus_off)
{
    write_enable(60);
    bridge_can_bus_off(); /* only the event, the state has already recovered */
    k_msleep(30);
    zassert_false(port_writable);
    k_msleep(300);
    zassert_equal(seen_a.status.reason, LOCK_BUS_OFF);

    write_enable(60); /* an old event does not lock again */
    k_msleep(30);
    zassert_true(port_writable);
}

ZTEST(bridge, test_nobody_acknowledges)
{
    write_enable(60);
    port_send_error = -EBUSY;
    send_frame();
    zassert_equal(seen_a.code, RES_TX_STUCK);
    port_send_error = -EIO;
    send_frame();
    zassert_equal(seen_a.code, RES_CAN_ERROR);
}

ZTEST(bridge, test_mode_change_fails)
{
    const uint8_t arm[] = {60, 0, 0};

    write_enable(60);
    command(&link_a, MSG_LOCK, NULL, 0);
    port_error = -EIO;
    command(&link_a, MSG_ARM, arm, sizeof(arm));
    zassert_equal(seen_a.code, RES_CAN_ERROR);
    zassert_equal(seen_a.status.state, STATE_FAULT);
    send_frame();
    zassert_equal(seen_a.code, RES_LOCKED);

    port_error = 0;
    wait_alive(1500);
    zassert_equal(seen_a.status.state, STATE_LISTEN_ONLY, "recovers by itself, but locked");
    zassert_false(port_writable);
}

ZTEST(bridge, test_only_one_session)
{
    const uint8_t frame[] = {1, 0x23, 0x01, 0, 0, 0xff};

    write_enable(60);
    command(&link_b, MSG_HELLO, NULL, 0);
    zassert_equal(seen_b.code, RES_NO_SESSION);
    command(&link_b, MSG_SEND, frame, sizeof(frame));
    zassert_equal(seen_b.code, RES_NO_SESSION);
    command(&link_b, MSG_LOCK, NULL, 0);
    zassert_equal(seen_b.code, RES_NO_SESSION);
    zassert_equal(port_sent, 0);
    zassert_true(port_writable);
}

ZTEST(bridge, test_wrong_version)
{
    const uint8_t msg[] = {PROTO_VERSION + 1, MSG_HELLO, 0, 0};

    bridge_link_rx(&link_a, msg, sizeof(msg));
    k_msleep(30);
    zassert_equal(seen_a.code, RES_VERSION);
}

ZTEST_SUITE(bridge, NULL, NULL, before, NULL, NULL);
