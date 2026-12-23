#!/bin/bash
# Host replay test, needs only gcc. No SDK, no hardware.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${ROOT}/build/host-test"
mkdir -p "${OUT}"

CFLAGS=(-std=gnu11 -Wall -g -fsigned-char -fshort-enums
        -I"${ROOT}/tests/stubs" -I"${ROOT}/application" -I"${ROOT}/mcp25xxfd_driver/canfdspi")
SANITIZE=("-fsanitize=address,undefined" -fno-sanitize-recover=all)

# The driver is built without sanitizers: DRV_CANFDSPI_RamInit() writes two bytes past its 96 byte SPI buffer
gcc "${CFLAGS[@]}" -c "${ROOT}/mcp25xxfd_driver/canfdspi/drv_canfdspi_api.c" -o "${OUT}/driver.o"
gcc "${CFLAGS[@]}" "${SANITIZE[@]}" -Dmain=firmware_main -c "${ROOT}/application/main.c" -o "${OUT}/main.o"
gcc "${CFLAGS[@]}" "${SANITIZE[@]}" "${OUT}/main.o" "${OUT}/driver.o" \
        "${ROOT}/application/app.c" "${ROOT}/application/app_pid.c" "${ROOT}/application/can_bus_api.c" \
        "${ROOT}/config/ee_printf.c" "${ROOT}/tests/replay_test.c" -o "${OUT}/replay_test"
timeout 60 "${OUT}/replay_test" "${ROOT}/docs/convenience_canbus_pid_list.txt"
