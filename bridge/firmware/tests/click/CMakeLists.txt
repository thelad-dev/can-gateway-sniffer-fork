cmake_minimum_required(VERSION 3.20.0)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(click_test)

target_include_directories(app PRIVATE ${ZEPHYR_BASE}/drivers/can)
target_sources(app PRIVATE src/main.c ../../src/gpio_level_irq.c)

# The loopback mode of the Zephyr driver is the external one, which also drives the bus pins.
# For this test only, the driver gets the internal one. Zephyr itself stays unchanged.
set_source_files_properties(${ZEPHYR_BASE}/drivers/can/can_mcp251xfd.c
    TARGET_DIRECTORY drivers__can
    PROPERTIES COMPILE_OPTIONS "-I${ZEPHYR_BASE}/drivers/can;-include;${CMAKE_CURRENT_SOURCE_DIR}/src/internal_loopback.h")
