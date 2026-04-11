#ifndef CAN_BUS_API_H
#define CAN_BUS_API_H

#include <stdbool.h>
#include <stdint.h>

#include "drv_canfdspi_api.h"
#include "drv_canfdspi_register.h"

/*
 * Thin CAN bus abstraction over the MCP25xxFD driver.
 * Application modules should include this API instead of direct DRV_* calls.
 */

void can_bus_reset(uint8_t bus_index);
void can_bus_enable_ecc(uint8_t bus_index);
void can_bus_init_ram(uint8_t bus_index, uint8_t fill_value);
void can_bus_configure(uint8_t bus_index, const CAN_CONFIG *config);

void can_bus_transmit_queue_configure_object_reset(CAN_TX_QUEUE_CONFIG *cfg);
void can_bus_transmit_queue_configure(uint8_t bus_index, const CAN_TX_QUEUE_CONFIG *cfg);
void can_bus_transmit_channel_configure_object_reset(CAN_TX_FIFO_CONFIG *cfg);
void can_bus_transmit_channel_configure(uint8_t bus_index, uint8_t channel, const CAN_TX_FIFO_CONFIG *cfg);

void can_bus_receive_channel_configure_object_reset(CAN_RX_FIFO_CONFIG *cfg);
void can_bus_receive_channel_configure(uint8_t bus_index, uint8_t channel, const CAN_RX_FIFO_CONFIG *cfg);

void can_bus_filter_object_configure(uint8_t bus_index, CAN_FILTER filter, const CAN_FILTEROBJ_ID *obj);
void can_bus_filter_mask_configure(uint8_t bus_index, CAN_FILTER filter, const CAN_MASKOBJ_ID *mask);
void can_bus_filter_to_fifo_link(uint8_t bus_index, CAN_FILTER filter, uint8_t fifo, bool enable);

void can_bus_bit_time_configure(uint8_t bus_index, CAN_BITTIME_SETUP setup, CAN_SSP_MODE ssp_mode, CAN_SYSCLK_SPEED clk);
void can_bus_gpio_mode_configure(uint8_t bus_index, GPIO_PIN_MODE mode0, GPIO_PIN_MODE mode1);
void can_bus_receive_channel_event_enable(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_EVENT event);
void can_bus_module_event_enable(uint8_t bus_index, CAN_MODULE_EVENT event);
void can_bus_operation_mode_select(uint8_t bus_index, CAN_OPERATION_MODE mode);
void can_bus_module_event_clear(uint8_t bus_index, CAN_MODULE_EVENT event);

void can_bus_read_byte_array(uint8_t bus_index, uint16_t address, uint8_t *buffer, uint16_t length);
void can_bus_write_byte_array(uint8_t bus_index, uint16_t address, const uint8_t *buffer, uint16_t length);

void can_bus_transmit_channel_load(uint8_t bus_index, CAN_FIFO_CHANNEL channel, CAN_TX_MSGOBJ *tx_obj, uint8_t *txd, CAN_DLC dlc, bool flush);
void can_bus_receive_channel_event_get(uint8_t bus_index, CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT *flags);
void can_bus_receive_message_get(uint8_t bus_index, CAN_FIFO_CHANNEL channel, CAN_RX_MSGOBJ *rx_obj, uint8_t *rxd, CAN_DLC dlc);

#endif /* CAN_BUS_API_H */
