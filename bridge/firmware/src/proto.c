#include "proto.h"

#include <string.h>

static uint8_t *put16(uint8_t *p, uint16_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    return p + 2;
}

static uint8_t *put32(uint8_t *p, uint32_t v)
{
    return put16(put16(p, v), v >> 16);
}

static uint16_t get16(const uint8_t *p)
{
    return p[0] | (uint16_t)(p[1] << 8);
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | ((uint32_t)get16(p + 2) << 16);
}

static uint8_t *put_hdr(uint8_t *p, uint8_t type, uint16_t seq)
{
    *p++ = PROTO_VERSION;
    *p++ = type;
    return put16(p, seq);
}

size_t proto_info(uint8_t *buf, uint16_t seq, const struct proto_info *info)
{
    uint8_t *p = put_hdr(buf, MSG_INFO, seq);

    *p++ = info->simulated ? 1 : 0;
    memcpy(p, info->fw, 3);
    p = put32(p + 3, info->bitrate);
    p = put32(p, info->boot_id);
    *p++ = info->max_ids;
    p = put16(p, info->max_per_id);
    p = put16(p, info->max_total);
    p = put16(p, info->max_arm_s);
    return p - buf;
}

size_t proto_status(uint8_t *buf, uint16_t seq, const struct proto_status *status)
{
    uint8_t *p = put_hdr(buf, MSG_STATUS, seq);

    *p++ = status->state;
    *p++ = status->reason;
    *p++ = status->bus;
    *p++ = status->tec;
    *p++ = status->rec;
    *p++ = status->n_allow;
    p = put32(p, status->remaining_ms);
    p = put32(p, status->rx_total);
    p = put32(p, status->sent);
    p = put32(p, status->dropped);
    p = put32(p, status->overruns);
    p = put32(p, status->tx_ok);
    p = put32(p, status->tx_err);
    return p - buf;
}

size_t proto_result(uint8_t *buf, uint16_t seq, uint16_t cmd_seq, uint8_t cmd_type, uint8_t code)
{
    uint8_t *p = put_hdr(buf, MSG_RESULT, seq);

    p = put16(p, cmd_seq);
    *p++ = cmd_type;
    *p++ = code;
    return p - buf;
}

size_t proto_frames_begin(uint8_t *buf, uint16_t seq, uint64_t base_us, uint32_t sent_before,
                          uint32_t dropped)
{
    uint8_t *p = put_hdr(buf, MSG_FRAMES, seq);

    p = put32(p, base_us);
    p = put32(p, base_us >> 32);
    p = put32(p, sent_before);
    p = put32(p, dropped);
    return p - buf;
}

size_t proto_frames_add(uint8_t *buf, size_t len, size_t max, uint64_t base_us,
                        const struct bridge_frame *frame)
{
    bool ext = frame->info & FRAME_EXT;
    size_t data_len = (frame->info & FRAME_RTR) ? 0 : (frame->info & FRAME_LEN_MASK);
    /* Echo and reception come from different threads, so a frame can be slightly older */
    uint64_t dt = frame->time_us > base_us ? frame->time_us - base_us : 0;
    uint8_t *p = buf + len;

    if (data_len > 8 || dt > UINT16_MAX || len + 3 + (ext ? 4 : 2) + data_len > max) {
        return 0;
    }
    *p++ = frame->info;
    p = put16(p, dt);
    p = ext ? put32(p, frame->id) : put16(p, frame->id);
    memcpy(p, frame->data, data_len);
    return p + data_len - buf;
}

bool proto_parse_hdr(const uint8_t *msg, size_t len, struct proto_hdr *hdr)
{
    if (len < PROTO_HDR_LEN || len > PROTO_MAX_MSG) {
        return false;
    }
    hdr->version = msg[0];
    hdr->type = msg[1];
    hdr->seq = get16(msg + 2);
    return true;
}

bool proto_id_valid(uint32_t id)
{
    return (id & ID_EXT) ? (id & ~ID_EXT) <= 0x1FFFFFFF : id <= 0x7FF;
}

int proto_parse_allow(const uint8_t *payload, size_t len, struct allow_entry *out, size_t max)
{
    size_t n = len / 6;

    if (len % 6 != 0 || n > max) {
        return -1;
    }
    for (size_t i = 0; i < n; i++) {
        out[i].id = get32(payload + 6 * i);
        out[i].per_second = get16(payload + 6 * i + 4);
    }
    return n;
}

bool proto_parse_arm(const uint8_t *payload, size_t len, uint16_t *seconds, uint8_t *flags)
{
    if (len != 3) {
        return false;
    }
    *seconds = get16(payload);
    *flags = payload[2];
    return true;
}

bool proto_parse_send(const uint8_t *payload, size_t len, struct bridge_frame *frame)
{
    size_t data_len;

    if (len < 5) {
        return false;
    }
    memset(frame, 0, sizeof(*frame));
    frame->info = payload[0];
    frame->id = get32(payload + 1);
    data_len = (frame->info & FRAME_RTR) ? 0 : (frame->info & FRAME_LEN_MASK);
    if ((frame->info & ~(FRAME_LEN_MASK | FRAME_EXT | FRAME_RTR)) != 0 ||
        (frame->info & FRAME_LEN_MASK) > 8 || len != 5 + data_len || (frame->id & ID_EXT) != 0 ||
        !proto_id_valid(frame->id | ((frame->info & FRAME_EXT) ? ID_EXT : 0))) {
        return false;
    }
    memcpy(frame->data, payload + 5, data_len);
    return true;
}
