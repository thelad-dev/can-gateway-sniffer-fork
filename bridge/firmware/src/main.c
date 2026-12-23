#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "bridge.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

int main(void)
{
    int ret;

    bridge_start();

    ret = link_uart_start();
    if (ret != 0) {
        LOG_ERR("USB link failed (%d)", ret);
    }
#if defined(CONFIG_BT)
    ret = link_ble_start();
    if (ret != 0) {
        LOG_ERR("BLE link failed (%d)", ret);
    }
#endif
    return 0;
}
