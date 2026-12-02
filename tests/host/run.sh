#!/bin/sh
# Host-side checks for the parts of this firmware that a compiler cannot verify:
# protocol constants and CRC-16 vectors, frame_build() wire assembly, USB CDC
# accept/drop transport, DSP windowing and peak search, and linker placement of
# the DMA buffer.
#
#   ./tests/host/run.sh
#
# Two kinds of check live here, on purpose, because both are silent on target:
#
#   behavioral  compiles real modules from src/{proto,link,dsp}/ for the host
#               against minimal stubs in tests/host/stubs/
#   placement   links nothing; reads the cross-built ELF and asserts that
#               .adc_buffer is NOBITS at the expected address
#
# The placement check needs a completed firmware build; the C host checks do
# not, and are the ones to run while editing.

set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
HOST_CC=${HOST_CC:-cc}
OUT="$ROOT/build/host-tests"
ELF="$ROOT/build/release/h7_scope.elf"

fails=0
note() { printf '\n== %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; fails=$((fails + 1)); }

mkdir -p "$OUT"

note "protocol: crc and frame layout"
# crc16.c is deliberately free of HAL and RTOS dependencies so it can be
# compiled for the host without stubs.
"$HOST_CC" -std=c11 -O1 -Wall -Wextra -Werror \
    -I"$ROOT/src/include" \
    "$ROOT/tests/host/test_proto.c" \
    "$ROOT/src/proto/crc16.c" \
    -o "$OUT/test_proto"
"$OUT/test_proto" || fail "protocol checks"

note "frame: frame_build() golden 6167-byte image and CRC coverage"
"$HOST_CC" -std=c11 -O1 -Wall -Wextra -Werror \
    -I"$ROOT/tests/host/stubs" \
    -I"$ROOT/src/include" \
    "$ROOT/tests/host/test_frame.c" \
    "$ROOT/src/proto/frame.c" \
    "$ROOT/src/proto/crc16.c" \
    -o "$OUT/test_frame"
"$OUT/test_frame" || fail "frame checks"

note "link: usb_tx_frame() accept/drop stats across OK, BUSY, and error"
"$HOST_CC" -std=c11 -O1 -Wall -Wextra -Werror \
    -I"$ROOT/tests/host/stubs" \
    -I"$ROOT/src/include" \
    "$ROOT/tests/host/test_usb_tx.c" \
    "$ROOT/src/link/usb_tx.c" \
    -o "$OUT/test_usb_tx"
"$OUT/test_usb_tx" || fail "usb_tx checks"

note "dsp: window, rfft layout, and peak bin search"
"$HOST_CC" -std=c11 -O1 -Wall -Wextra -Werror \
    -I"$ROOT/tests/host/stubs" \
    -I"$ROOT/src/include" \
    "$ROOT/tests/host/test_dsp.c" \
    "$ROOT/src/dsp/dsp_fft.c" \
    -lm \
    -o "$OUT/test_dsp"
"$OUT/test_dsp" || fail "dsp checks"

note "placement: .adc_buffer in the firmware ELF"
if [ ! -f "$ELF" ]; then
    printf 'skip: no %s (run cmake --build --preset release first)\n' "$ELF"
else
    PATH_TOOLS=${ARM_TOOLCHAIN_BIN:-}
    if [ -n "$PATH_TOOLS" ]; then
        READELF="$PATH_TOOLS/arm-none-eabi-readelf"
        NM="$PATH_TOOLS/arm-none-eabi-nm"
    else
        READELF=arm-none-eabi-readelf
        NM=arm-none-eabi-nm
    fi

    # The buffer must be NOLOAD: no Flash cost, no startup copy. A PROGBITS
    # section here means the array gained an initialiser somewhere.
    line=$("$READELF" -S "$ELF" | grep '\.adc_buffer' || true)
    if [ -z "$line" ]; then
        fail ".adc_buffer section is missing from the ELF"
    else
        case "$line" in
            *NOBITS*) printf 'ok   .adc_buffer is NOBITS\n' ;;
            *)        fail ".adc_buffer is not NOBITS: $line" ;;
        esac

        # The exported symbols, not the section header: the header starts where
        # .data ended, which is 7840 B before the buffer itself.
        s=$("$NM" "$ELF" | awk '$3 == "_sadc_buffer" { print $1 }')
        e=$("$NM" "$ELF" | awk '$3 == "_eadc_buffer" { print $1 }')
        if [ -z "$s" ] || [ -z "$e" ]; then
            fail "_sadc_buffer/_eadc_buffer not exported"
        else
            printf 'ok   .adc_buffer spans %s..%s\n' "$s" "$e"
            [ "$s" = "24002000" ] || fail "_sadc_buffer is $s, expected 24002000"
            [ "$e" = "24004000" ] || fail "_eadc_buffer is $e, expected 24004000"
        fi
    fi

    # The AXI SRAM region is 512 KB at 0x24000000; the buffer has to be inside it
    # and 8 KB aligned, because that is what the MPU region is configured for.
    printf '     (8 KB alignment is asserted by the linker script ALIGN(8192))\n'
fi

if [ "$fails" -ne 0 ]; then
    printf '\n%d group(s) failed\n' "$fails"
    exit 1
fi
printf '\nall host checks passed\n'
