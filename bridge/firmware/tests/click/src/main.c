/*
 * First test on the hardware: board and click only, nothing on the CAN connector.
 *
 * The controller runs in internal loopback. It receives its own frames, and its
 * transmit pin stays idle.
 */
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/can.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include <can_mcp251xfd.h>

#define CAN_NODE DT_CHOSEN(zephyr_canbus)
#define FRAMES   4000

static const struct device *const can = DEVICE_DT_GET(CAN_NODE);
static const struct spi_dt_spec spi =
    SPI_DT_SPEC_GET(CAN_NODE, SPI_WORD_SET(8) | SPI_TRANSFER_MSB);

CAN_MSGQ_DEFINE(received, 64);

/* Reads a register past the driver */
static uint32_t read_register(uint16_t address)
{
    uint8_t out[6] = {0x30 | (address >> 8), address & 0xff};
    uint8_t in[6] = {0};
    const struct spi_buf out_buf = {.buf = out, .len = sizeof(out)};
    const struct spi_buf in_buf = {.buf = in, .len = sizeof(in)};
    const struct spi_buf_set out_set = {.buffers = &out_buf, .count = 1};
    const struct spi_buf_set in_set = {.buffers = &in_buf, .count = 1};

    zassert_ok(spi_transceive_dt(&spi, &out_set, &in_set));
    return sys_get_le32(&in[2]);
}

static uint32_t mode(void)
{
    return FIELD_GET(MCP251XFD_REG_CON_OPMOD_MASK, read_register(MCP251XFD_REG_CON));
}

static void check(struct can_frame out)
{
    struct can_frame in;

    zassert_ok(can_send(can, &out, K_MSEC(100), NULL, NULL), "not sent, ID 0x%x", out.id);
    zassert_ok(k_msgq_get(&received, &in, K_MSEC(100)), "not received, ID 0x%x", out.id);
    zassert_equal(in.id, out.id);
    zassert_equal(in.dlc, out.dlc);
    zassert_equal(in.flags, out.flags);
    if ((out.flags & CAN_FRAME_RTR) == 0) {
        zassert_mem_equal(in.data, out.data, out.dlc);
    }
}

static void *setup(void)
{
    const struct can_filter standard = {.flags = 0};
    const struct can_filter extended = {.flags = CAN_FILTER_IDE};

    /* The driver resets the controller at boot, checks its clock and claims the interrupt */
    zassert_true(device_is_ready(can), "no answer: check slot, seat and VIO SEL");
    zassert_ok(can_set_mode(can, CAN_MODE_LOOPBACK));
    zassert_true(can_add_rx_filter_msgq(can, &received, &standard) >= 0);
    zassert_true(can_add_rx_filter_msgq(can, &received, &extended) >= 0);
    return NULL;
}

static void before(void *fixture)
{
    (void)can_stop(can);
    zassert_ok(can_start(can));
    k_msgq_purge(&received);
    /* Not a single frame may be sent in any other mode */
    zassert_equal(mode(), MCP251XFD_REG_CON_MODE_INT_LOOPBACK, "not in internal loopback");
}

ZTEST(click, test_1_registers)
{
    const uint32_t osc = read_register(MCP251XFD_REG_OSC);

    TC_PRINT("OSC 0x%08x\n", osc);
    for (int i = 0; i < 1000; i++) {
        zassert_equal(read_register(MCP251XFD_REG_OSC), osc, "SPI is not reliable");
    }
}

ZTEST(click, test_2_frames)
{
    struct can_frame frame = {.data = {0x00, 0xff, 0x55, 0xaa, 0x01, 0x80, 0x7f, 0xfe}};

    for (frame.dlc = 0; frame.dlc <= 8; frame.dlc++) {
        frame.flags = 0;
        frame.id = 0;
        check(frame);
        frame.id = CAN_STD_ID_MASK;
        check(frame);
        frame.flags = CAN_FRAME_IDE;
        frame.id = CAN_EXT_ID_MASK;
        check(frame);
        frame.flags = CAN_FRAME_RTR;
        frame.id = 0x123;
        check(frame);
    }
}

static void sent(const struct device *dev, int error, void *user_data)
{
    if (error != 0) {
        atomic_inc(user_data);
    }
}

/* Sending and receiving at once is more than the bridge has to do on a full bus */
ZTEST(click, test_3_full_load)
{
    static ATOMIC_DEFINE(seen, FRAMES);
    static atomic_t errors;
    struct can_frame frame = {.id = 0x123, .dlc = 8};
    struct can_frame in;
    uint32_t count = 0;
    const int64_t start = k_uptime_get();
    int64_t last = start;

    for (uint32_t i = 0; i < FRAMES; i++) {
        sys_put_le32(i, frame.data);
        zassert_ok(can_send(can, &frame, K_MSEC(100), sent, &errors));
        while (k_msgq_get(&received, &in, i + 1 < FRAMES ? K_NO_WAIT : K_MSEC(100)) == 0) {
            const uint32_t number = sys_get_le32(in.data);

            /* The controller does not keep the order of waiting frames with the same ID */
            zassert_true(number < FRAMES, "damaged frame");
            zassert_false(atomic_test_and_set_bit(seen, number), "frame %u twice", number);
            count++;
            last = k_uptime_get();
        }
    }

    TC_PRINT("%u of %u frames in %lld ms, %lld per second, %u overruns\n", count, FRAMES,
             last - start, count * 1000LL / MAX(last - start, 1),
             can_stats_get_rx_overruns(can));
    zassert_equal(atomic_get(&errors), 0);
    zassert_equal(can_stats_get_rx_overruns(can), 0);
    zassert_equal(count, FRAMES);
}

ZTEST_SUITE(click, NULL, setup, before, NULL, NULL);
