#!/bin/bash
# Host replay test, needs only gcc. No SDK, no hardware.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CAPTURE="${ROOT}/docs/convenience_canbus_pid_list.txt"
CFLAGS=(-std=gnu11 -Wall -g -fsigned-char -fshort-enums
        -I"${ROOT}/tests/stubs" -I"${ROOT}/application" -I"${ROOT}/mcp25xxfd_driver/canfdspi")
SANITIZE=("-fsanitize=address,undefined" -fno-sanitize-recover=all)

# Usage: run_variant <name> [extra compiler flags]
run_variant() {
        local out="${ROOT}/build/host-test/$1"
        shift
        mkdir -p "${out}"
        # The driver is built without sanitizers: DRV_CANFDSPI_RamInit() writes two bytes past its 96 byte SPI buffer
        gcc "${CFLAGS[@]}" "$@" -c "${ROOT}/mcp25xxfd_driver/canfdspi/drv_canfdspi_api.c" -o "${out}/driver.o"
        gcc "${CFLAGS[@]}" "$@" "${SANITIZE[@]}" -Dmain=firmware_main -c "${ROOT}/application/main.c" -o "${out}/main.o"
        gcc "${CFLAGS[@]}" "$@" "${SANITIZE[@]}" "${out}/main.o" "${out}/driver.o" \
                "${ROOT}/application/app.c" "${ROOT}/application/app_pid.c" "${ROOT}/application/can_bus_api.c" \
                "${ROOT}/config/ee_printf.c" "${ROOT}/tests/replay_test.c" -o "${out}/replay_test"
        timeout 60 "${out}/replay_test" "${CAPTURE}"
        timeout 60 "${out}/replay_test" "${CAPTURE}" stuck
}

run_variant default # as shipped: must stay silent
run_variant tx-enabled -DCAN_TX_ENABLED=1
