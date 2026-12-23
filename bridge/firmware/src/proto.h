/* Wire format between bridge and portal, see Docs/Markdown/protokoll.md */
#ifndef PROTO_H
#define PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROTO_VERSION 1
#define PROTO_HDR_LEN 4
#define PROTO_MAX_MSG 244

enum proto_type {
    MSG_INFO = 0x01,
    MSG_FRAMES = 0x02,
    MSG_STATUS = 0x03,
    MSG_RESULT = 0x04,
    MSG_HELLO = 0x81,
    MSG_KEEPALIVE = 0x82,
    MSG_ALLOW = 0x83,
    MSG_ARM = 0x84,
    MSG_LOCK = 0x85,
    MSG_SEND = 0x86,
};

enum proto_result {
    RES_OK = 0,
    RES_LOCKED = 1,
    RES_ID_NOT_ALLOWED = 2,
    RES_RATE = 3,
    RES_INVALID = 4,
    RES_BUS_SILENT = 5,
    RES_LIST_EMPTY = 6,
    RES_LOCK_FIRST = 7,
    RES_NO_SESSION = 8,
    RES_CAN_ERROR = 9,
    RES_VERSION = 10,
    RES_TX_STUCK = 11,
};

enum bridge_state {
    STATE_LISTEN_ONLY = 0,
    STATE_WRITE = 1,
    STATE_FAULT = 2,
};

enum lock_reason {
    LOCK_BOOT = 0,
    LOCK_COMMAND = 1,
    LOCK_EXPIRED = 2,
    LOCK_LINK_LOST = 3,
    LOCK_NO_KEEPALIVE = 4,
    LOCK_BUS_OFF = 5,
    LOCK_CAN_ERROR = 6,
};

#define FRAME_LEN_MASK 0x0F
#define FRAME_EXT      0x10
#define FRAME_RTR      0x20
#define FRAME_TX       0x40

/* Bit 31 marks a 29 bit ID wherever an ID travels as u32 in a command */
#define ID_EXT 0x80000000u

#define ARM_FLAG_SILENT_BUS 0x01

struct bridge_frame {
    uint64_t time_us;
    uint32_t id;
    uint8_t info; /* FRAME_* */
    uint8_t data[8];
};

struct proto_info {
    bool simulated;
    uint8_t fw[3];
    uint32_t bitrate;
    uint32_t boot_id;
    uint8_t max_ids;
    uint16_t max_per_id;
    uint16_t max_total;
    uint16_t max_arm_s;
};

struct proto_status {
    uint8_t state;
    uint8_t reason;
    uint8_t bus;
    uint8_t tec;
    uint8_t rec;
    uint8_t n_allow;
    uint32_t remaining_ms;
    uint32_t rx_total;
    uint32_t sent;
    uint32_t dropped;
    uint32_t overruns;
    uint32_t tx_ok;
    uint32_t tx_err;
};

struct proto_hdr {
    uint8_t version;
    uint8_t type;
    uint16_t seq;
};

struct allow_entry {
    uint32_t id; /* ID_EXT marks a 29 bit ID */
    uint16_t per_second;
};

/* Encoders write a complete message and return its length. buf holds PROTO_MAX_MSG bytes. */
size_t proto_info(uint8_t *buf, uint16_t seq, const struct proto_info *info);
size_t proto_status(uint8_t *buf, uint16_t seq, const struct proto_status *status);
size_t proto_result(uint8_t *buf, uint16_t seq, uint16_t cmd_seq, uint8_t cmd_type, uint8_t code);
size_t proto_frames_begin(uint8_t *buf, uint16_t seq, uint64_t base_us, uint32_t sent_before,
                          uint32_t dropped);
/* Appends a frame. Returns the new length, or 0 if it does not fit into max or into the time range. */
size_t proto_frames_add(uint8_t *buf, size_t len, size_t max, uint64_t base_us,
                        const struct bridge_frame *frame);

/* Decoders return false if the message is malformed. payload starts after the header. */
bool proto_parse_hdr(const uint8_t *msg, size_t len, struct proto_hdr *hdr);
/* Returns the number of entries, or -1 */
int proto_parse_allow(const uint8_t *payload, size_t len, struct allow_entry *out, size_t max);
bool proto_parse_arm(const uint8_t *payload, size_t len, uint16_t *seconds, uint8_t *flags);
bool proto_parse_send(const uint8_t *payload, size_t len, struct bridge_frame *frame);

/* An ID with ID_EXT set may use 29 bits, any other 11 */
bool proto_id_valid(uint32_t id);

#endif
