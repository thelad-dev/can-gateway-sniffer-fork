#include "bridge.h"

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>

#include <zephyr/app_version.h>

#if defined(CONFIG_WATCHDOG)
#include <zephyr/drivers/watchdog.h>
#endif

#include "can_port.h"
#include "guard.h"

LOG_MODULE_REGISTER(bridge, LOG_LEVEL_INF);

#define STATUS_PERIOD_MS  250
#define FAULT_RETRY_MS    1000
#define FLUSH_MS          20
#define WATCHDOG_MS       1000

/*
 * Two threads. The control thread owns the lock and the CAN mode and never waits
 * for a link, so a stuck link cannot keep the bus writable. The telemetry thread
 * does all the sending and may block.
 */

struct command {
    const struct link *link;
    uint16_t len; /* 0: link is gone */
    uint8_t msg[PROTO_MAX_MSG];
};

struct answer {
    const struct link *link;
    uint8_t type; /* MSG_INFO starts a new session in the telemetry thread */
    union {
        struct proto_status status;
        struct {
            uint16_t seq;
            uint8_t type;
            uint8_t code;
        } result;
    };
};

K_MSGQ_DEFINE(command_q, sizeof(struct command), 32, 8);
K_MSGQ_DEFINE(answer_q, sizeof(struct answer), 32, 8);
K_MSGQ_DEFINE(frame_q, sizeof(struct bridge_frame), CONFIG_BRIDGE_FRAME_QUEUE, 8);

static uint32_t boot_id;

/* Written by the control thread */
static atomic_ptr_t owner; /* link of the current session, or NULL */
static struct guard guard;
static bool fault;
static uint8_t lock_reason;
static int64_t owner_seen_ms;

/* Written by interrupts and the CAN driver */
static atomic_t rx_total;
static atomic_t tx_ok;
static atomic_t tx_err;
static atomic_t last_rx_ms; /* low 32 bits of the uptime, valid if rx_total is not 0 */
static atomic_t bus_off;

/* Per session, reset by the telemetry thread */
static atomic_t dropped;
static uint32_t sent;

/* ------------------------------------------------------- from CAN port -- */

static void queue_frame(const struct bridge_frame *frame)
{
    if (atomic_ptr_get(&owner) != NULL && k_msgq_put(&frame_q, frame, K_NO_WAIT) != 0) {
        atomic_inc(&dropped);
    }
}

void bridge_can_rx(const struct bridge_frame *frame)
{
    atomic_set(&last_rx_ms, (atomic_val_t)k_uptime_get_32());
    atomic_inc(&rx_total);
    queue_frame(frame);
}

void bridge_can_tx_done(const struct bridge_frame *frame, int error)
{
    struct bridge_frame echo = *frame;

    if (error != 0) {
        atomic_inc(&tx_err);
        return;
    }
    atomic_inc(&tx_ok);
    echo.info |= FRAME_TX;
    queue_frame(&echo);
}

void bridge_can_bus_off(void)
{
    atomic_set(&bus_off, 1);
}

/* ----------------------------------------------------------- from links -- */

void bridge_link_rx(const struct link *link, const uint8_t *msg, size_t len)
{
    struct command cmd = {.link = link, .len = len};

    if (len == 0 || len > sizeof(cmd.msg)) {
        return;
    }
    memcpy(cmd.msg, msg, len);
    /* A lost command stays unanswered, the portal reports it */
    (void)k_msgq_put(&command_q, &cmd, K_NO_WAIT);
}

void bridge_link_down(const struct link *link)
{
    const struct command cmd = {.link = link, .len = 0};

    /* If the queue is full, the missing keepalive ends the session */
    (void)k_msgq_put(&command_q, &cmd, K_NO_WAIT);
}

/* ------------------------------------------------------ control thread -- */

static void send_status(void)
{
    struct answer a = {.link = atomic_ptr_get(&owner), .type = MSG_STATUS};
    struct can_port_status port;

    if (a.link == NULL) {
        return;
    }
    can_port_get_status(&port);
    a.status = (struct proto_status){
        .state = fault ? STATE_FAULT : guard.armed ? STATE_WRITE : STATE_LISTEN_ONLY,
        .reason = lock_reason,
        .bus = port.bus,
        .tec = port.tec,
        .rec = port.rec,
        .n_allow = guard.n_ids,
        .remaining_ms = guard_remaining_ms(&guard, k_uptime_get()),
        .rx_total = atomic_get(&rx_total),
        .overruns = port.overruns,
        .tx_ok = atomic_get(&tx_ok),
        .tx_err = atomic_get(&tx_err),
    };
    (void)k_msgq_put(&answer_q, &a, K_NO_WAIT);
}

static void send_result(const struct link *link, const struct proto_hdr *hdr, uint8_t code)
{
    struct answer a = {.link = link, .type = MSG_RESULT};

    a.result.seq = hdr->seq;
    a.result.type = hdr->type;
    a.result.code = code;
    (void)k_msgq_put(&answer_q, &a, K_NO_WAIT);
}

static void lock(enum lock_reason reason)
{
    bool was_writable = guard.armed;

    guard_lock(&guard);
    if (was_writable || fault) {
        fault = can_port_set_writable(false) != 0;
    }
    if (was_writable) {
        lock_reason = reason;
        LOG_INF("Locked, reason %d", reason);
    }
    send_status();
}

static void end_session(enum lock_reason reason)
{
    LOG_INF("Session on %s ended", ((const struct link *)atomic_ptr_get(&owner))->name);
    atomic_ptr_set(&owner, NULL);
    lock(reason);
    (void)guard_set_allow(&guard, NULL, 0);
}

static uint8_t arm(const uint8_t *payload, size_t len)
{
    int64_t now = k_uptime_get();
    bool was_writable = guard.armed;
    int64_t last_rx = -1;
    uint16_t seconds;
    uint8_t flags;
    uint8_t code;

    if (!proto_parse_arm(payload, len, &seconds, &flags)) {
        return RES_INVALID;
    }
    if (fault) {
        return RES_CAN_ERROR;
    }
    if (atomic_get(&rx_total) != 0) {
        last_rx = now - (uint32_t)((uint32_t)now - (uint32_t)atomic_get(&last_rx_ms));
    }
    code = guard_arm(&guard, now, seconds, flags, last_rx);
    if (code == RES_OK && !was_writable) {
        atomic_clear(&bus_off);
        if (can_port_set_writable(true) != 0) {
            lock(LOCK_CAN_ERROR);
            return RES_CAN_ERROR;
        }
        LOG_INF("Writable for %u s", seconds);
    }
    return code;
}

static uint8_t send_frame(const uint8_t *payload, size_t len)
{
    struct bridge_frame frame;
    uint8_t code;

    if (!proto_parse_send(payload, len, &frame)) {
        return RES_INVALID;
    }
    code = guard_check_send(&guard, k_uptime_get(), &frame);
    if (code != RES_OK) {
        return code;
    }
    switch (can_port_send(&frame)) {
    case 0:
        return RES_OK;
    case -EBUSY:
        return RES_TX_STUCK;
    default:
        return RES_CAN_ERROR;
    }
}

static uint8_t handle_message(const struct link *link, const struct proto_hdr *hdr,
                              const uint8_t *payload, size_t len)
{
    struct allow_entry allow[GUARD_MAX_IDS];
    int n;

    switch (hdr->type) {
    case MSG_ALLOW:
        n = proto_parse_allow(payload, len, allow, ARRAY_SIZE(allow));
        return guard_set_allow(&guard, allow, n);
    case MSG_ARM:
        return arm(payload, len);
    case MSG_LOCK:
        lock(LOCK_COMMAND);
        return RES_OK;
    case MSG_SEND:
        return send_frame(payload, len);
    default:
        return RES_INVALID;
    }
}

static void handle_command(const struct command *cmd)
{
    const struct link *current = atomic_ptr_get(&owner);
    struct proto_hdr hdr;
    uint8_t code;

    if (cmd->len == 0) {
        if (cmd->link == current) {
            end_session(LOCK_LINK_LOST);
        }
        return;
    }
    if (!proto_parse_hdr(cmd->msg, cmd->len, &hdr)) {
        return;
    }
    if (hdr.version != PROTO_VERSION) {
        send_result(cmd->link, &hdr, RES_VERSION);
        return;
    }
    if (current != NULL && cmd->link != current) {
        send_result(cmd->link, &hdr, RES_NO_SESSION);
        return;
    }
    if (hdr.type == MSG_HELLO) {
        const struct answer hello = {.link = cmd->link, .type = MSG_INFO};

        if (current != NULL) {
            /* The portal was restarted within the keepalive time */
            end_session(LOCK_LINK_LOST);
        }
        if (k_msgq_put(&answer_q, &hello, K_NO_WAIT) != 0) {
            return; /* the portal tries again */
        }
        owner_seen_ms = k_uptime_get();
        atomic_ptr_set(&owner, (void *)cmd->link);
        LOG_INF("Session on %s", cmd->link->name);
        send_status();
        return;
    }
    if (current == NULL) {
        send_result(cmd->link, &hdr, RES_NO_SESSION);
        return;
    }
    owner_seen_ms = k_uptime_get();
    if (hdr.type == MSG_KEEPALIVE) {
        return;
    }
    code = handle_message(cmd->link, &hdr, cmd->msg + PROTO_HDR_LEN, cmd->len - PROTO_HDR_LEN);
    send_result(cmd->link, &hdr, code);
    if (hdr.type != MSG_SEND) {
        send_status();
    }
}

static void control_poll(int64_t now)
{
    static int64_t next_status, next_retry;

    if (atomic_ptr_get(&owner) != NULL && now - owner_seen_ms > GUARD_KEEPALIVE_MS) {
        end_session(LOCK_NO_KEEPALIVE);
    }
    if (guard_expired(&guard, now)) {
        lock(LOCK_EXPIRED);
    }
    /* The controller returns from bus-off within milliseconds, polling its state would miss it */
    if (guard.armed && atomic_get(&bus_off) != 0) {
        lock(LOCK_BUS_OFF);
    }
    if (fault && now >= next_retry) {
        next_retry = now + FAULT_RETRY_MS;
        fault = can_port_set_writable(false) != 0;
    }
    if (now >= next_status) {
        next_status = now + STATUS_PERIOD_MS;
        send_status();
    }
}

#if defined(CONFIG_WATCHDOG)
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static int watchdog_channel = -1;

static void watchdog_start(void)
{
    const struct wdt_timeout_cfg config = {
        .window.max = WATCHDOG_MS,
        .flags = WDT_FLAG_RESET_SOC,
    };

    watchdog_channel = wdt_install_timeout(watchdog, &config);
    if (watchdog_channel < 0 || wdt_setup(watchdog, WDT_OPT_PAUSE_HALTED_BY_DBG) != 0) {
        LOG_ERR("No watchdog");
        watchdog_channel = -1;
    }
}

static void watchdog_feed(void)
{
    if (watchdog_channel >= 0) {
        (void)wdt_feed(watchdog, watchdog_channel);
    }
}
#else
static void watchdog_start(void) { }
static void watchdog_feed(void) { }
#endif

static void control_thread(void *p1, void *p2, void *p3)
{
    static struct command cmd;

    watchdog_start();
    while (true) {
        if (k_msgq_get(&command_q, &cmd, K_MSEC(10)) == 0) {
            handle_command(&cmd);
        }
        control_poll(k_uptime_get());
        watchdog_feed();
    }
}

/* ---------------------------------------------------- telemetry thread -- */

static void send_answer(const struct link **session, const struct answer *a, uint16_t *seq)
{
    uint8_t msg[64];
    size_t len;

    switch (a->type) {
    case MSG_INFO: {
        const struct proto_info info = {
            .simulated = can_port_simulated(),
            .fw = {APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_PATCHLEVEL},
            .bitrate = can_port_bitrate(),
            .boot_id = boot_id,
            .max_ids = GUARD_MAX_IDS,
            .max_per_id = GUARD_MAX_PER_ID,
            .max_total = GUARD_MAX_TOTAL,
            .max_arm_s = GUARD_MAX_ARM_S,
        };

        *session = a->link;
        sent = 0;
        k_msgq_purge(&frame_q);
        atomic_clear(&dropped);
        len = proto_info(msg, *seq, &info);
        break;
    }
    case MSG_STATUS: {
        struct proto_status status = a->status;

        /* Counted here, so that the numbers fit to the messages before this one */
        status.sent = sent;
        status.dropped = atomic_get(&dropped);
        len = proto_status(msg, *seq, &status);
        break;
    }
    default:
        len = proto_result(msg, *seq, a->result.seq, a->result.type, a->result.code);
        break;
    }
    (*seq)++;
    (void)a->link->send(msg, len);
}

static void telemetry_thread(void *p1, void *p2, void *p3)
{
    static uint8_t msg[PROTO_MAX_MSG];
    const struct link *session = NULL;
    struct bridge_frame frame;
    bool have_frame = false; /* did not fit into the last message */
    uint16_t seq = 0;

    while (true) {
        struct answer a;
        int64_t flush_at;
        uint64_t base_us;
        size_t len, next, max;
        uint32_t count = 0;

        while (k_msgq_get(&answer_q, &a, K_NO_WAIT) == 0) {
            if (a.type == MSG_INFO) {
                have_frame = false;
            }
            send_answer(&session, &a, &seq);
        }
        if (!have_frame && k_msgq_get(&frame_q, &frame, K_MSEC(5)) != 0) {
            continue;
        }
        have_frame = false;
        if (session == NULL) {
            continue;
        }

        base_us = frame.time_us;
        max = MIN(session->max_len(), sizeof(msg));
        len = proto_frames_begin(msg, seq++, base_us, sent, atomic_get(&dropped));
        flush_at = k_uptime_get() + FLUSH_MS;
        while ((next = proto_frames_add(msg, len, max, base_us, &frame)) != 0) {
            len = next;
            count++;
            if (k_msgq_get(&frame_q, &frame, K_TIMEOUT_ABS_MS(flush_at)) != 0) {
                break;
            }
            have_frame = true;
        }
        if (next != 0) {
            have_frame = false;
        }
        if (count == 0) {
            /* Not even one frame fits, the link is not usable yet */
            have_frame = false;
            count = 1;
        } else {
            (void)session->send(msg, len);
        }
        /* Also counts what the link did not take, the portal sees the gap */
        sent += count;
    }
}

K_THREAD_STACK_DEFINE(control_stack, 2048);
K_THREAD_STACK_DEFINE(telemetry_stack, 3072);
static struct k_thread control_data, telemetry_data;

void bridge_start(void)
{
    k_tid_t tid;

    boot_id = sys_rand32_get();
    guard_init(&guard);
    fault = can_port_init() != 0 || can_port_set_writable(false) != 0;

    tid = k_thread_create(&control_data, control_stack, K_THREAD_STACK_SIZEOF(control_stack),
                          control_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(0), 0, K_NO_WAIT);
    k_thread_name_set(tid, "control");
    tid = k_thread_create(&telemetry_data, telemetry_stack, K_THREAD_STACK_SIZEOF(telemetry_stack),
                          telemetry_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(5), 0, K_NO_WAIT);
    k_thread_name_set(tid, "telemetry");
}
