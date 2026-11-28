#!/usr/bin/env bash
# OTA rollback test in Espressif QEMU.
#
# Flash a normal image to ota_0 and a deliberately crashing image to ota_1,
# point otadata at ota_1, boot it, and verify that the bootloader rolls back to
# ota_0 instead of leaving the device in a bootloop.
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

export PATH="${HOME}/.local/bin:${HOME}/.platformio/penv/bin:${PATH}"

BUILD_MAIN="${ROOT}/.pio/build/esp32s3"
BUILD_TEST="${ROOT}/.pio/build/esp32s3_ota_test"
FLASH_IMAGE="${BUILD_MAIN}/qemu_ota_rollback.bin"
OTADATA="${BUILD_MAIN}/qemu_otadata.bin"
UART_LOG="${BUILD_MAIN}/qemu_ota_rollback.log"
QEMU_TIMEOUT="${QEMU_TIMEOUT:-35}"
QEMU_PSRAM_MB="${QEMU_PSRAM_MB:-8}"
QEMU_BIN="${QEMU_BIN:-qemu-system-xtensa}"
PIO="${PIO:-pio}"

fail() {
  echo "FAIL: $*" >&2
  exit 1
}

if ! command -v "$QEMU_BIN" >/dev/null 2>&1; then
  fail "qemu-system-xtensa is not installed (run scripts/install_qemu.sh)"
fi
if ! "$QEMU_BIN" -machine help 2>/dev/null | grep -qw esp32s3; then
  fail "$QEMU_BIN does not support the esp32s3 machine"
fi

echo "==> Building normal firmware"
"$PIO" run -e esp32s3
echo "==> Building crash-on-ota_1 test firmware"
"$PIO" run -e esp32s3_ota_test

for artifact in bootloader.bin partitions.bin firmware.bin; do
  [[ -s "${BUILD_MAIN}/${artifact}" ]] || fail "missing ${BUILD_MAIN}/${artifact}"
done
[[ -s "${BUILD_TEST}/firmware.bin" ]] || fail "missing ${BUILD_TEST}/firmware.bin"

ESPTOOL=()
if [[ -n "${ESPTOOL_BIN:-}" ]]; then
  ESPTOOL=("${ESPTOOL_BIN}")
elif [[ -x "${HOME}/.platformio/penv/bin/esptool.py" ]]; then
  ESPTOOL=("${HOME}/.platformio/penv/bin/esptool.py")
elif command -v esptool.py >/dev/null 2>&1; then
  ESPTOOL=("$(command -v esptool.py)")
elif command -v esptool >/dev/null 2>&1; then
  ESPTOOL=("$(command -v esptool)")
else
  ESPTOOL=(python3 -m esptool)
fi

MERGE_CMD="merge-bin"
if ! "${ESPTOOL[@]}" --help 2>&1 | grep -q "merge-bin"; then
  MERGE_CMD="merge_bin"
fi

# otadata: one valid entry for ota_1; the other sector stays 0xFF.
python3 - "$OTADATA" <<'PY'
import struct, sys, zlib
path = sys.argv[1]
buf = bytearray(b'\xff' * 0x2000)
seq = 2
crc = zlib.crc32(struct.pack('<I', seq), 0xffffffff) & 0xffffffff
buf[0x0000:0x0020] = struct.pack('<I20sII', seq, b'\0' * 20,
                                  0, crc)
with open(path, 'wb') as fh:
    fh.write(buf)
PY

echo "==> Merging OTA rollback flash image"
"${ESPTOOL[@]}" --chip esp32s3 "$MERGE_CMD" \
  -o "$FLASH_IMAGE" \
  --flash_mode qio --flash_freq 80m --flash_size 16MB \
  0x0 "${BUILD_MAIN}/bootloader.bin" \
  0x8000 "${BUILD_MAIN}/partitions.bin" \
  0xe000 "$OTADATA" \
  0x10000 "${BUILD_MAIN}/firmware.bin" \
  0x600000 "${BUILD_TEST}/firmware.bin"
truncate -s 16M "$FLASH_IMAGE"

echo "==> Running QEMU for ${QEMU_TIMEOUT}s"
set +e
timeout "${QEMU_TIMEOUT}s" "$QEMU_BIN" \
  -nographic \
  -machine esp32s3 \
  -m "${QEMU_PSRAM_MB}M" \
  -global driver=ssi_psram,property=is_octal,value=true \
  -drive "file=${FLASH_IMAGE},if=mtd,format=raw" \
  >"$UART_LOG" 2>&1
QEMU_STATUS=$?
set -e

if [[ "$QEMU_STATUS" -ne 0 && "$QEMU_STATUS" -ne 124 ]]; then
  tail -80 "$UART_LOG" >&2 || true
  fail "QEMU exited with status ${QEMU_STATUS}"
fi

CLEAN_LOG="${UART_LOG}.clean"
sed -E $'s/\x1B\\[[0-9;]*[mK]//g; s/\r$//' "$UART_LOG" >"$CLEAN_LOG"

echo "==> Checking rollback UART output"
grep -Fq -- "ota test: crashing pending ota_1 image" "$CLEAN_LOG" ||
  fail "test image did not run from ota_1"
grep -Fq -- "boot: running from ota_0" "$CLEAN_LOG" ||
  fail "bootloader did not roll back to ota_0"
grep -Fq -- "boot: services started" "$CLEAN_LOG" ||
  fail "rolled-back image did not finish boot"

OTA1_COUNT="$(grep -c "boot: running from ota_1" "$CLEAN_LOG" || true)"
OTA0_COUNT="$(grep -c "boot: running from ota_0" "$CLEAN_LOG" || true)"
echo "  ota_1 boots: ${OTA1_COUNT}, ota_0 boots: ${OTA0_COUNT}"
if [[ "$OTA1_COUNT" -ne 1 || "$OTA0_COUNT" -ne 1 ]]; then
  fail "expected exactly one ota_1 boot and one ota_0 boot"
fi

echo "QEMU OTA rollback test: OK (UART: ${UART_LOG})"
