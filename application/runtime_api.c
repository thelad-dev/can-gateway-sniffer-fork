#include "runtime_api.h"

#include <stdbool.h>
#include <stdint.h>

#include "hw_cpm.h"
#include "hw_gpio.h"
#include "hw_wkup.h"
#include "sys_clock_mgr.h"
#include "sys_power_mgr.h"
#include "ad_spi.h"

#include "platform_devices.h"

typedef struct {
        volatile uint16_t *transferred;
} spi_cb_ctx_t;

static ad_spi_handle_t mcp2518fd_hdl;
static ad_spi_handle_t mcp2518fd_hdl2;

static void spi_cb_no_preempt(void *user_data, uint16_t transferred)
{
        spi_cb_ctx_t *ctx = (spi_cb_ctx_t *)user_data;
        *(ctx->transferred) = transferred;
}

void runtime_clock_init(void)
{
        cm_sys_clk_init(sysclk_XTAL32M);
        cm_apb_set_clock_divider(apb_div1);
        cm_ahb_set_clock_divider(ahb_div1);
        cm_lp_clk_init();
        pm_sleep_mode_set(pm_mode_active);
        cm_sys_clk_set(sysclk_PLL96);
        pm_set_sys_wakeup_mode(pm_sys_wakeup_mode_fast);
}

void runtime_peripherals_init(void (*periph_init_cb)(void))
{
        pm_system_init(periph_init_cb);
}

void runtime_wakeup_init(void (*cb)(void))
{
#if dg_configUSE_HW_WKUP
        hw_wkup_init(NULL);
        /* Only the first INT line is used from both MSC2518FD */
        hw_wkup_configure_pin(INT_PORT, INT_PIN, true, HW_WKUP_PIN_STATE_LOW);
        hw_wkup_configure_pin(INT2_PORT, INT2_PIN, true, HW_WKUP_PIN_STATE_LOW);
        hw_wkup_configure_pin(KEY1_PORT, KEY1_PIN, true, HW_WKUP_PIN_STATE_HIGH);
        hw_wkup_set_debounce_time(0);
        hw_wkup_register_key_interrupt(cb, 1);
        hw_wkup_enable_irq();
#else
        (void)cb;
#endif
}

void runtime_wakeup_clear_status(void)
{
        hw_wkup_clear_status(INT_PORT, 1 << INT_PIN);
        hw_wkup_clear_status(INT2_PORT, 1 << INT2_PIN);
        hw_wkup_clear_status(KEY1_PORT, 1 << KEY1_PIN);
}

void runtime_gpio_init_default(void)
{
        static const gpio_config gpio_cfg[] = {
                HW_GPIO_PINCONFIG(KEY1_PORT, KEY1_PIN, INPUT_PULLDOWN, GPIO, true),
                HW_GPIO_PINCONFIG(LED1_PORT, LED1_PIN, OUTPUT, GPIO, true),
                /* The 3 interrupt lines from 1rst MSC2518FD  */
                HW_GPIO_PINCONFIG(INT_PORT,  INT_PIN,  INPUT, GPIO, true),
                HW_GPIO_PINCONFIG(INT0_PORT, INT0_PIN, INPUT, GPIO, true),
                HW_GPIO_PINCONFIG(INT1_PORT, INT1_PIN, INPUT, GPIO, true),
                /* The 3 interrupt lines from 2nd MSC2518FD */
                HW_GPIO_PINCONFIG(INT2_PORT,  INT2_PIN,  INPUT, GPIO, true),
                HW_GPIO_PINCONFIG(INT20_PORT, INT20_PIN, INPUT, GPIO, true),
                HW_GPIO_PINCONFIG(INT21_PORT, INT21_PIN, INPUT, GPIO, true),
                HW_GPIO_PINCONFIG_END // important!!!
        };
        hw_gpio_configure(gpio_cfg);
}

bool runtime_k1_button_pressed(void)
{
        return hw_gpio_get_pin_status(KEY1_PORT, KEY1_PIN);
}

bool runtime_int_detected(void)
{
        return !hw_gpio_get_pin_status(INT_PORT, INT_PIN);
}

bool runtime_int2_detected(void)
{
        return !hw_gpio_get_pin_status(INT2_PORT, INT2_PIN);
}

void runtime_spi_open_handles(void)
{
        mcp2518fd_hdl = ad_spi_open(MSC2518FD);
        mcp2518fd_hdl2 = ad_spi_open(MSC2518FD2);
}

int8_t runtime_spi_transfer_data(uint8_t spiSlaveDeviceIndex, uint8_t *spiTxData, uint8_t *spiRxData, uint16_t spiTransferSize)
{
        volatile uint16_t spi_transferred = (uint16_t)-1;
        volatile uint16_t spi2_transferred = (uint16_t)-1;
        spi_cb_ctx_t spi_ctx = { .transferred = &spi_transferred };
        spi_cb_ctx_t spi2_ctx = { .transferred = &spi2_transferred };

        if (spiSlaveDeviceIndex) {
                ad_spi_activate_cs(mcp2518fd_hdl2);
                ad_spi_write_read_async(mcp2518fd_hdl2, spiTxData, spiTransferSize, spiRxData, spiTransferSize, spi_cb_no_preempt, &spi2_ctx);
                while (spi2_transferred == (uint16_t)-1) {
                }
                ad_spi_deactivate_cs_when_spi_done(mcp2518fd_hdl2);
                return 0;
        }

        ad_spi_activate_cs(mcp2518fd_hdl);
        ad_spi_write_read_async(mcp2518fd_hdl, spiTxData, spiTransferSize, spiRxData, spiTransferSize, spi_cb_no_preempt, &spi_ctx);
        while (spi_transferred == (uint16_t)-1) {
        }
        ad_spi_deactivate_cs_when_spi_done(mcp2518fd_hdl);
        return 0;
}
