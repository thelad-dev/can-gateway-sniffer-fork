#!/bin/bash

set -euo pipefail

BUILD_DIR="${1:-build/arm-release}"
ezFlashCLI image_flash "${BUILD_DIR}/q3obdutility.bin"
