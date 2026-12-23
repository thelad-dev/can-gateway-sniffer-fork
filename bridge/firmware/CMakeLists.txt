cmake_minimum_required(VERSION 3.20.0)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(can_bridge)

target_sources(app PRIVATE
    src/main.c src/bridge.c src/guard.c src/proto.c src/link_uart.c)
target_sources_ifdef(CONFIG_BT app PRIVATE src/link_ble.c)

if(CONFIG_BRIDGE_SIMULATED_BUS)
    target_sources(app PRIVATE src/can_port_sim.c)
else()
    target_sources(app PRIVATE src/can_port.c src/gpio_level_irq.c)
endif()
