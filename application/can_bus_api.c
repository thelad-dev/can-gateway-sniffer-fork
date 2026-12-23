#include "can_bus_api.h"

#include "osal.h"

int8_t can_bus_reset(uint8_t bus_index)
{
        return DRV_CANFDSPI_Reset(bus_index);
}

int8_t can_bus_enable_ecc(uint8_t bus_index)
{
        return DRV_CANFDSPI_EccEnable(bus_index);
}

int8_t can_bus_init_ram(uint8_t bus_index, uint8_t fill_value)
{
        return DRV_CANFDSPI_RamInit(bus_index, fill_value);
}

int8_t can_bus_configure(uint8_t bus_index, CAN_CONFIG *config)
{
        return DRV_CANFDSPI_Configure(bus_index, config);
}

void can_bus_transmit_queue_configure_object_reset(CAN_TX_QUEUE_CONFIG *cfg)
{
        DRV_CANFDSPI_TransmitQueueConfigureObjectReset(cfg);
}

int8_t can_bus_transmit_queue_configure(uint8_t bus_index, CAN_TX_QUEUE_CONFIG *cfg)
{
        return DRV_CANFDSPI_TransmitQueueConfigure(bus_index, cfg);
}

void can_bus_transmit_channel_configure_object_reset(CAN_TX_FIFO_CONFIG *cfg)
{
        DRV_CANFDSPI_TransmitChannelConfigureObjectReset(cfg);
}

int8_t can_bus_transmit_channel_configure(uint8_t bus_index, uint8_t channel, CAN_TX_FIFO_CONFIG *cfg)
{
        return DRV_CANFDSPI_TransmitChannelConfigure(bus_index, channel, cfg);
}

void can_bus_receive_channel_configure_object_reset(CAN_RX_FIFO_CONFIG *cfg)
{
        DRV_CANFDSPI_ReceiveChannelConfigureObjectReset(cfg);
}

int8_t can_bus_receive_channel_configure(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_CONFIG *cfg)
{
        return DRV_CANFDSPI_ReceiveChannelConfigure(bus_index, channel, cfg);
}

int8_t can_bus_filter_object_configure(uint8_t bus_index, CAN_FILTER filter, CAN_FILTEROBJ_ID *obj)
{
        return DRV_CANFDSPI_FilterObjectConfigure(bus_index, filter, obj);
}

int8_t can_bus_filter_mask_configure(uint8_t bus_index, CAN_FILTER filter, CAN_MASKOBJ_ID *mask)
{
        return DRV_CANFDSPI_FilterMaskConfigure(bus_index, filter, mask);
}

int8_t can_bus_filter_to_fifo_link(uint8_t bus_index, CAN_FILTER filter, uint8_t fifo, bool enable)
{
        return DRV_CANFDSPI_FilterToFifoLink(bus_index, filter, fifo, enable);
}

int8_t can_bus_bit_time_configure(uint8_t bus_index, CAN_BITTIME_SETUP setup, CAN_SSP_MODE ssp_mode, CAN_SYSCLK_SPEED clk)
{
        return DRV_CANFDSPI_BitTimeConfigure(bus_index, setup, ssp_mode, clk);
}

int8_t can_bus_gpio_mode_configure(uint8_t bus_index, GPIO_PIN_MODE mode0, GPIO_PIN_MODE mode1)
{
        return DRV_CANFDSPI_GpioModeConfigure(bus_index, mode0, mode1);
}

int8_t can_bus_receive_channel_event_enable(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_EVENT event)
{
        return DRV_CANFDSPI_ReceiveChannelEventEnable(bus_index, channel, event);
}

int8_t can_bus_module_event_enable(uint8_t bus_index, CAN_MODULE_EVENT event)
{
        return DRV_CANFDSPI_ModuleEventEnable(bus_index, event);
}

int8_t can_bus_operation_mode_select(uint8_t bus_index, CAN_OPERATION_MODE mode)
{
        return DRV_CANFDSPI_OperationModeSelect(bus_index, mode);
}

int8_t can_bus_start(uint8_t bus_index)
{
        const CAN_OPERATION_MODE mode = CAN_TX_ENABLED ? CAN_CLASSIC_MODE : CAN_LISTEN_ONLY_MODE;

        can_bus_operation_mode_select(bus_index, mode);
        for (uint8_t i = 0; i < 10; i++) { // The controller changes mode only once the bus is idle
                if (DRV_CANFDSPI_OperationModeGet(bus_index) == mode) {
                        return 0;
                }
                OS_DELAY(OS_MS_2_TICKS(10));
        }
        can_bus_operation_mode_select(bus_index, CAN_CONFIGURATION_MODE);
        return -1;
}

int8_t can_bus_module_event_clear(uint8_t bus_index, CAN_MODULE_EVENT event)
{
        return DRV_CANFDSPI_ModuleEventClear(bus_index, event);
}

int8_t can_bus_read_byte_array(uint8_t bus_index, uint16_t address, uint8_t *buffer, uint16_t length)
{
        return DRV_CANFDSPI_ReadByteArray(bus_index, address, buffer, length);
}

int8_t can_bus_write_byte_array(uint8_t bus_index, uint16_t address, uint8_t *buffer, uint16_t length)
{
        return DRV_CANFDSPI_WriteByteArray(bus_index, address, buffer, length);
}

int8_t can_bus_transmit_channel_load(uint8_t bus_index, uint8_t channel, CAN_TX_MSGOBJ *header, uint8_t *data, uint32_t payload_len, bool flush)
{
#if CAN_TX_ENABLED
        return DRV_CANFDSPI_TransmitChannelLoad(bus_index, channel, header, data, payload_len, flush);
#else
        return -1; // Transmit lock: leave the FIFO untouched
#endif
}

int8_t can_bus_receive_channel_event_get(uint8_t bus_index, uint8_t channel, CAN_RX_FIFO_EVENT *event_flags)
{
        return DRV_CANFDSPI_ReceiveChannelEventGet(bus_index, channel, event_flags);
}

int8_t can_bus_receive_message_get(uint8_t bus_index, uint8_t channel, CAN_RX_MSGOBJ *header, uint8_t *data, uint8_t payload_len)
{
        return DRV_CANFDSPI_ReceiveMessageGet(bus_index, channel, header, data, payload_len);
}
