#include <string.h>

#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include "guard.h"
#include "proto.h"
#include "vectors.h"

/* ------------------------------------------------------------- protocol -- */

static void check_vector(const uint8_t *buf, size_t len, const char *hex)
{
    uint8_t want[PROTO_MAX_MSG];
    size_t want_len = hex2bin(hex, strlen(hex), want, sizeof(want));

    zassert_equal(len, want_len, "length %zu, want %zu", len, want_len);
    zassert_mem_equal(buf, want, len);
}

static size_t load(const char *hex, uint8_t *buf, struct proto_hdr *hdr)
{
    size_t len = hex2bin(hex, strlen(hex), buf, PROTO_MAX_MSG);

    zassert_true(proto_parse_hdr(buf, len, hdr));
    zassert_equal(hdr->version, PROTO_VERSION);
    return len - PROTO_HDR_LEN;
}

ZTEST(proto, test_encode_vectors)
{
    uint8_t buf[PROTO_MAX_MSG];
    const struct proto_info info = {
        .simulated = true, .fw = {1, 2, 3}, .bitrate = 500000, .boot_id = 0x11223344,
        .max_ids = 16, .max_per_id = 100, .max_total = 200, .max_arm_s = 300,
    };
    const struct proto_status status = {
        .state = STATE_WRITE, .reason = LOCK_EXPIRED, .bus = 2, .tec = 1, .rec = 130, .n_allow = 2,
        .remaining_ms = 59000, .rx_total = 5000, .sent = 4990, .dropped = 10, .overruns = 1,
        .tx_ok = 12, .tx_err = 2,
    };
    const uint64_t base = 0x100000005ULL;
    const struct bridge_frame frames[] = {
        {.time_us = base, .id = 0x123, .info = 2, .data = {0xaa, 0xbb}},
        {.time_us = base + 300, .id = 0x1abcde01, .info = 1 | FRAME_EXT | FRAME_TX, .data = {0x7f}},
        {.time_us = base + 65535, .id = 0x7ff, .info = 4 | FRAME_RTR},
    };
    size_t len;

    check_vector(buf, proto_info(buf, 7, &info), VEC_INFO);
    check_vector(buf, proto_status(buf, 9, &status), VEC_STATUS);
    check_vector(buf, proto_result(buf, 10, 513, MSG_SEND, RES_ID_NOT_ALLOWED), VEC_RESULT);

    len = proto_frames_begin(buf, 8, base, 1000, 3);
    ARRAY_FOR_EACH(frames, i) {
        len = proto_frames_add(buf, len, sizeof(buf), base, &frames[i]);
        zassert_not_equal(len, 0);
    }
    check_vector(buf, len, VEC_FRAMES);
}

ZTEST(proto, test_decode_vectors)
{
    uint8_t buf[PROTO_MAX_MSG];
    struct proto_hdr hdr;
    struct allow_entry allow[4];
    struct bridge_frame frame;
    uint16_t seconds;
    uint8_t flags;
    size_t len;

    len = load(VEC_HELLO, buf, &hdr);
    zassert_equal(hdr.type, MSG_HELLO);
    zassert_equal(hdr.seq, 1);
    zassert_equal(len, 0);

    len = load(VEC_ALLOW, buf, &hdr);
    zassert_equal(hdr.type, MSG_ALLOW);
    zassert_equal(proto_parse_allow(buf + PROTO_HDR_LEN, len, allow, 4), 2);
    zassert_equal(allow[0].id, 0x123);
    zassert_equal(allow[0].per_second, 10);
    zassert_equal(allow[1].id, 0x1abcde01 | ID_EXT);
    zassert_equal(allow[1].per_second, 1);
    zassert_equal(proto_parse_allow(buf + PROTO_HDR_LEN, len, allow, 1), -1);
    zassert_equal(proto_parse_allow(buf + PROTO_HDR_LEN, len - 1, allow, 4), -1);

    len = load(VEC_ARM, buf, &hdr);
    zassert_equal(hdr.type, MSG_ARM);
    zassert_true(proto_parse_arm(buf + PROTO_HDR_LEN, len, &seconds, &flags));
    zassert_equal(seconds, 60);
    zassert_equal(flags, ARM_FLAG_SILENT_BUS);
    zassert_false(proto_parse_arm(buf + PROTO_HDR_LEN, len - 1, &seconds, &flags));

    len = load(VEC_SEND, buf, &hdr);
    zassert_equal(hdr.type, MSG_SEND);
    zassert_true(proto_parse_send(buf + PROTO_HDR_LEN, len, &frame));
    zassert_equal(frame.id, 0x123);
    zassert_equal(frame.info, 3);
    zassert_mem_equal(frame.data, ((uint8_t[]){1, 2, 3}), 3);
    zassert_false(proto_parse_send(buf + PROTO_HDR_LEN, len - 1, &frame));
}

ZTEST(proto, test_send_rejects_malformed)
{
    struct bridge_frame frame;
    const uint8_t too_long[14] = {9};
    const uint8_t std_id_too_big[] = {0, 0x00, 0x08, 0, 0};
    const uint8_t ext_id_too_big[] = {FRAME_EXT, 0, 0, 0, 0x20};
    const uint8_t echo_flag[] = {FRAME_TX, 1, 0, 0, 0};

    zassert_false(proto_parse_send(too_long, sizeof(too_long), &frame));
    zassert_false(proto_parse_send(std_id_too_big, sizeof(std_id_too_big), &frame));
    zassert_false(proto_parse_send(ext_id_too_big, sizeof(ext_id_too_big), &frame));
    zassert_false(proto_parse_send(echo_flag, sizeof(echo_flag), &frame));
}

ZTEST(proto, test_frames_limits)
{
    uint8_t buf[PROTO_MAX_MSG];
    struct bridge_frame frame = {.time_us = 1000, .id = 0x100, .info = 8};
    size_t len = proto_frames_begin(buf, 0, 1000, 0, 0);
    size_t next;
    int n = 0;

    while ((next = proto_frames_add(buf, len, sizeof(buf), 1000, &frame)) != 0) {
        len = next;
        n++;
    }
    zassert_equal(n, 17, "the link budget assumes 17 frames per message, got %d", n);

    len = proto_frames_begin(buf, 0, 1000, 0, 0);
    frame.time_us = 1000 + 65536;
    zassert_equal(proto_frames_add(buf, len, sizeof(buf), 1000, &frame), 0);
    frame.time_us = 900; /* echo overtaken by a received frame */
    zassert_not_equal(proto_frames_add(buf, len, sizeof(buf), 1000, &frame), 0);
    zassert_equal(buf[len + 1] | buf[len + 2], 0);
}

/* ---------------------------------------------------------------- guard -- */

static struct guard g;
static const struct bridge_frame f123 = {.id = 0x123, .info = 1};

static void allow(uint32_t id, uint16_t per_second)
{
    const struct allow_entry e = {.id = id, .per_second = per_second};

    zassert_equal(guard_set_allow(&g, &e, 1), RES_OK);
}

static void before(void *fixture)
{
    ARG_UNUSED(fixture);
    guard_init(&g);
}

ZTEST(guard, test_locked_after_start)
{
    zassert_equal(guard_check_send(&g, 0, &f123), RES_LOCKED);
    zassert_equal(guard_arm(&g, 0, 10, ARM_FLAG_SILENT_BUS, -1), RES_LIST_EMPTY);
    zassert_equal(guard_check_send(&g, 0, &f123), RES_LOCKED);
    allow(0x123, 10);
    zassert_equal(guard_check_send(&g, 0, &f123), RES_LOCKED);
}

ZTEST(guard, test_arm_limits)
{
    allow(0x123, 10);
    zassert_equal(guard_arm(&g, 0, 0, ARM_FLAG_SILENT_BUS, -1), RES_INVALID);
    zassert_equal(guard_arm(&g, 0, GUARD_MAX_ARM_S + 1, ARM_FLAG_SILENT_BUS, -1), RES_INVALID);
    zassert_equal(guard_arm(&g, 0, 10, 0x80, 0), RES_INVALID);
    zassert_false(g.armed);
}

ZTEST(guard, test_silent_bus)
{
    allow(0x123, 10);
    zassert_equal(guard_arm(&g, 5000, 10, 0, -1), RES_BUS_SILENT);
    zassert_equal(guard_arm(&g, 5000, 10, 0, 2999), RES_BUS_SILENT);
    zassert_false(g.armed);
    zassert_equal(guard_arm(&g, 5000, 10, 0, 3000), RES_OK);
}

ZTEST(guard, test_expiry)
{
    allow(0x123, 100);
    zassert_equal(guard_arm(&g, 1000, 10, 0, 1000), RES_OK);
    zassert_equal(guard_remaining_ms(&g, 1500), 9500);
    zassert_equal(guard_check_send(&g, 10999, &f123), RES_OK);
    zassert_false(guard_expired(&g, 10999));
    /* Nothing goes out after the deadline, even if nobody has called guard_lock() yet */
    zassert_equal(guard_check_send(&g, 11000, &f123), RES_LOCKED);
    zassert_true(guard_expired(&g, 11000));
    zassert_equal(guard_remaining_ms(&g, 11000), 0);
}

ZTEST(guard, test_only_listed_ids)
{
    const struct bridge_frame other = {.id = 0x124, .info = 1};
    const struct bridge_frame same_number_29bit = {.id = 0x123, .info = 1 | FRAME_EXT};

    allow(0x123, 10);
    zassert_equal(guard_arm(&g, 0, 10, 0, 0), RES_OK);
    zassert_equal(guard_check_send(&g, 0, &other), RES_ID_NOT_ALLOWED);
    zassert_equal(guard_check_send(&g, 0, &same_number_29bit), RES_ID_NOT_ALLOWED);
    zassert_equal(guard_check_send(&g, 0, &f123), RES_OK);
    guard_lock(&g);
    zassert_equal(guard_check_send(&g, 0, &f123), RES_LOCKED);
}

ZTEST(guard, test_rate_per_id)
{
    int ok = 0;

    allow(0x123, 5);
    zassert_equal(guard_arm(&g, 0, 60, 0, 0), RES_OK);
    /* 10 s, one try per ms: never more than 5 in any second */
    for (int64_t t = 0; t < 10000; t++) {
        ok += guard_check_send(&g, t, &f123) == RES_OK;
    }
    zassert_equal(ok, 50, "%d", ok);
}

ZTEST(guard, test_rate_survives_rearming)
{
    allow(0x123, 1);
    zassert_equal(guard_arm(&g, 0, 60, 0, 0), RES_OK);
    zassert_equal(guard_check_send(&g, 0, &f123), RES_OK);
    guard_lock(&g);
    zassert_equal(guard_arm(&g, 10, 60, 0, 0), RES_OK);
    zassert_equal(guard_check_send(&g, 10, &f123), RES_RATE);
    zassert_equal(guard_check_send(&g, 1000, &f123), RES_OK);
}

ZTEST(guard, test_rate_total)
{
    struct allow_entry list[GUARD_MAX_IDS];
    int ok = 0;

    for (int i = 0; i < GUARD_MAX_IDS; i++) {
        list[i] = (struct allow_entry){.id = i, .per_second = GUARD_MAX_PER_ID};
    }
    zassert_equal(guard_set_allow(&g, list, GUARD_MAX_IDS), RES_OK);
    zassert_equal(guard_arm(&g, 0, 60, 0, 0), RES_OK);
    for (int i = 0; i < GUARD_MAX_IDS * GUARD_MAX_PER_ID; i++) {
        struct bridge_frame f = {.id = i % GUARD_MAX_IDS};

        ok += guard_check_send(&g, 0, &f) == RES_OK;
    }
    zassert_equal(ok, GUARD_MAX_TOTAL, "%d", ok);
}

ZTEST(guard, test_bad_lists)
{
    const struct allow_entry twice[] = {{0x10, 1}, {0x10, 2}};
    const struct allow_entry zero_rate = {0x10, 0};
    const struct allow_entry high_rate = {0x10, GUARD_MAX_PER_ID + 1};
    const struct allow_entry bad_id = {0x800, 1};

    allow(0x123, 5);
    zassert_equal(guard_set_allow(&g, twice, 2), RES_INVALID);
    zassert_equal(guard_set_allow(&g, &zero_rate, 1), RES_INVALID);
    zassert_equal(guard_set_allow(&g, &high_rate, 1), RES_INVALID);
    zassert_equal(guard_set_allow(&g, &bad_id, 1), RES_INVALID);
    zassert_equal(guard_set_allow(&g, NULL, -1), RES_INVALID);
    zassert_equal(guard_set_allow(&g, NULL, GUARD_MAX_IDS + 1), RES_INVALID);
    zassert_equal(g.n_ids, 1);
    zassert_equal(guard_arm(&g, 0, 60, 0, 0), RES_OK);
    zassert_equal(guard_set_allow(&g, NULL, 0), RES_LOCK_FIRST);
    guard_lock(&g);
    zassert_equal(guard_set_allow(&g, NULL, 0), RES_OK);
    zassert_equal(guard_arm(&g, 0, 60, 0, 0), RES_LIST_EMPTY);
}

ZTEST_SUITE(proto, NULL, NULL, NULL, NULL, NULL);
ZTEST_SUITE(guard, NULL, NULL, before, NULL, NULL);
