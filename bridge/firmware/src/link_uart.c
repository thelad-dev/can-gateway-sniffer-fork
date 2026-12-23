/* Byte stream link: COBS frames with a CRC */
#include <zephyr/data/cobs.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include "bridge.h"

#define SEND_TIMEOUT K_MSEC(100)
#define CRC_LEN      2

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(bridge_uart));

static struct cobs_decoder decoder;
static uint8_t rx_msg[PROTO_MAX_MSG + CRC_LEN];
static size_t rx_len;

/* Leading and trailing delimiter, one overhead byte: messages are shorter than 254 bytes */
static uint8_t tx_buf[PROTO_MAX_MSG + CRC_LEN + 3];
static size_t tx_len, tx_pos;
static K_SEM_DEFINE(tx_done, 0, 1);

static size_t uart_max_len(void)
{
    return PROTO_MAX_MSG;
}

static int uart_send(const uint8_t *msg, size_t len);

static const struct link uart_link = {
    .name = "USB",
    .send = uart_send,
    .max_len = uart_max_len,
};

static int on_decoded(const uint8_t *buf, size_t len, void *user_data)
{
    if (buf == NULL) {
        if (rx_len > CRC_LEN &&
            crc16_itu_t(0, rx_msg, rx_len - CRC_LEN) == sys_get_le16(&rx_msg[rx_len - CRC_LEN])) {
            bridge_link_rx(&uart_link, rx_msg, rx_len - CRC_LEN);
        }
        rx_len = 0;
        return 0;
    }
    if (rx_len + len > sizeof(rx_msg)) {
        return -ENOMEM;
    }
    memcpy(&rx_msg[rx_len], buf, len);
    rx_len += len;
    return 0;
}

static void on_uart(const struct device *dev, void *user_data)
{
    uint8_t buf[64];
    int n;

    uart_irq_update(dev);
    while (uart_irq_rx_ready(dev) && (n = uart_fifo_read(dev, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            /* Byte by byte, so that decoding goes on right after an error */
            if (cobs_decoder_write(&decoder, &buf[i], 1) < 0) {
                rx_len = 0;
            }
        }
    }
    if (uart_irq_tx_ready(dev) > 0) {
        if (tx_pos < tx_len) {
            n = uart_fifo_fill(dev, &tx_buf[tx_pos], tx_len - tx_pos);
            tx_pos += MAX(n, 0);
        }
        if (tx_pos >= tx_len) {
            uart_irq_tx_disable(dev);
            k_sem_give(&tx_done);
        }
    }
}

static int on_encoded(const uint8_t *buf, size_t len, void *user_data)
{
    if (tx_len + len > sizeof(tx_buf)) {
        return -ENOMEM;
    }
    memcpy(&tx_buf[tx_len], buf, len);
    tx_len += len;
    return 0;
}

/* Only called by the telemetry thread */
static int uart_send(const uint8_t *msg, size_t len)
{
    static struct cobs_encoder encoder;
    uint8_t crc[CRC_LEN];
    int ret;

    sys_put_le16(crc16_itu_t(0, msg, len), crc);
    tx_pos = 0;
    tx_len = 1;
    tx_buf[0] = 0; /* ends whatever an aborted message left behind */
    ret = cobs_encoder_init(&encoder, on_encoded, NULL, COBS_FLAG_TRAILING_DELIMITER);
    ret = ret < 0 ? ret : cobs_encoder_write(&encoder, msg, len);
    ret = ret < 0 ? ret : cobs_encoder_write(&encoder, crc, sizeof(crc));
    ret = ret < 0 ? ret : cobs_encoder_close(&encoder);
    if (ret < 0) {
        return ret;
    }

    k_sem_reset(&tx_done);
    uart_irq_tx_enable(uart);
    ret = k_sem_take(&tx_done, SEND_TIMEOUT);
    if (ret < 0) {
        uart_irq_tx_disable(uart);
    }
    return ret;
}

int link_uart_start(void)
{
    int ret;

    if (!device_is_ready(uart)) {
        return -ENODEV;
    }
    ret = cobs_decoder_init(&decoder, on_decoded, NULL, COBS_FLAG_TRAILING_DELIMITER);
    ret = ret < 0 ? ret : uart_irq_callback_set(uart, on_uart);
    if (ret == 0) {
        uart_irq_rx_enable(uart);
    }
    return ret;
}
