#ifndef CAN_BUS_API_H
#define CAN_BUS_API_H

#include <stdbool.h>
#include <stdint.h>

#include "drv_canfdspi_api.h"
#include "drv_canfdspi_register.h"

/*
 * Transmit lock, only changeable at build time.
 * 0: both controllers run in listen-only mode (no acknowledge, no error frames)
 *    and no frame is ever loaded into a TX FIFO.
 * 1: the controllers take part in the bus and the application transmits.
 */
#ifndef CAN_TX_ENABLED
#define CAN_TX_ENABLED 0
#endif

/*
 * Thin CAN bus abstraction over the MCP25xxFD driver.
 * Application modules should include this API instead of direct DRV_* calls.
 */

int8_t can_bus_reset(uint8_t bus_index);
int8_t can_bus_enable_ecc(uint8_t bus_index);
int8_t can_bus_init_ram(uint8_t bus_index, uint8_t fill_value);
int8_t can_bus_configure(uint8_t bus_index, CAN_CONFIG *config);

void can_bus_transmit_queue_configure_object_reset(CAN_TX_QUEUE_CONFIG *cfg);
int8_t can_bus_transmit_queue_configure(uint8_t bus_index, CAN_TX_QUEUE_CONFIG *cfg);
void can_bus_transmit_channel_configure_object_reset(CAN_TX_FIFO_CONFIG *cfg);
int8_t can_bus_transmit_channel_configure(uint8_t bus_index, uint8_t channel, CAN_TX_FIFO_CONFIG *cfg);

void can_bus_receive_channel_configure_object_reset(CAN_RX_FIFO_CONFIG *cfg);
int8_t can_bus_receive_channel_configure(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_CONFIG *cfg);

int8_t can_bus_filter_object_configure(uint8_t bus_index, CAN_FILTER filter, CAN_FILTEROBJ_ID *obj);
int8_t can_bus_filter_mask_configure(uint8_t bus_index, CAN_FILTER filter, CAN_MASKOBJ_ID *mask);
int8_t can_bus_filter_to_fifo_link(uint8_t bus_index, CAN_FILTER filter, uint8_t fifo, bool enable);

int8_t can_bus_bit_time_configure(uint8_t bus_index, CAN_BITTIME_SETUP setup, CAN_SSP_MODE ssp_mode, CAN_SYSCLK_SPEED clk);
int8_t can_bus_gpio_mode_configure(uint8_t bus_index, GPIO_PIN_MODE mode0, GPIO_PIN_MODE mode1);
int8_t can_bus_receive_channel_event_enable(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_EVENT event);
int8_t can_bus_module_event_enable(uint8_t bus_index, CAN_MODULE_EVENT event);
int8_t can_bus_operation_mode_select(uint8_t bus_index, CAN_OPERATION_MODE mode);
/* Enters the mode selected by CAN_TX_ENABLED and reads it back. On failure the controller is kept off the bus. */
int8_t can_bus_start(uint8_t bus_index);
int8_t can_bus_module_event_clear(uint8_t bus_index, CAN_MODULE_EVENT event);

int8_t can_bus_read_byte_array(uint8_t bus_index, uint16_t address, uint8_t *buffer, uint16_t length);
int8_t can_bus_write_byte_array(uint8_t bus_index, uint16_t address, uint8_t *buffer, uint16_t length);

int8_t can_bus_transmit_channel_load(uint8_t bus_index, uint8_t channel, CAN_TX_MSGOBJ *header, uint8_t *data, uint32_t payload_len, bool flush);
int8_t can_bus_receive_channel_event_get(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_EVENT *event_flags);
int8_t can_bus_receive_message_get(uint8_t bus_index, uint8_t channel, CAN_RX_MSGOBJ *header, uint8_t *data, uint8_t payload_len);

#endif /* CAN_BUS_API_H */
