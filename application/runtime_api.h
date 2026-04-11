#ifndef RUNTIME_API_H
#define RUNTIME_API_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Thin runtime abstraction over board/SDK specific APIs.
 * Application modules should include this header instead of SDK headers.
 */

void runtime_clock_init(void);
void runtime_peripherals_init(void (*periph_init_cb)(void));
void runtime_wakeup_init(void (*cb)(void));
void runtime_wakeup_clear_status(void);

void runtime_gpio_init_default(void);

bool runtime_k1_button_pressed(void);
bool runtime_int_detected(void);
bool runtime_int2_detected(void);

void runtime_spi_open_handles(void);
int8_t runtime_spi_transfer_data(uint8_t spiSlaveDeviceIndex, uint8_t *spiTxData, uint8_t *spiRxData, uint16_t spiTransferSize);

#endif /* RUNTIME_API_H */
