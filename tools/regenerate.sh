#!/bin/sh
# Regenerate the CubeMX half of this repository.
#
#   ./tools/regenerate.sh            check the pin, regenerate into build/regen/
#   ./tools/regenerate.sh --check    only verify the pin and report what it sees
#
# STM32CubeMX is not installed in the headless build environment, so gen/app/ is
# committed directly and the regenerate path below is documented-but-unexercised
# without CubeMX. The pinned versions below match the .ioc header.
#
# IMPORTANT -- the linker script is forked. This repository links
# ld/STM32H753ZITX_FLASH.ld, not gen/app/STM32H753ZITX_FLASH.ld, because the
# CubeMX version places ALIGN(8192) *inside* the .adc_buffer section instead of
# in its placement attribute. That costs 7840 B of AXI SRAM (section reports
# 16032 B for an 8192 B buffer) and, worse, makes the section's address differ
# from _sadc_buffer by that much -- so an MPU region read from the section header
# points 7840 B away from the buffer. See docs/flash-budget.md section 3.
#
# A regeneration WILL overwrite gen/app/STM32H753ZITX_FLASH.ld with the unfixed
# version. That is expected; the build ignores it. After regenerating, diff it
# against ld/ and re-apply the one-hunk patch documented in
# docs/BUILD-NOTES.md section 3. Do not point the build back at gen/app/.
#
# What this script deliberately does not do: it does not touch src/, cmake/,
# ld/ or hal_gen/ by hand. Regeneration writes into build/regen/, this script moves the
# result onto gen/app/ and hal_gen/drivers/, and then it prints the generated
# file list so the manifest in cmake/gen_app.cmake can be updated deliberately.
#
# Why the staging directory: CubeMX writes Core/, USB_DEVICE/, Middlewares/ and
# Drivers/ next to the .ioc. This repository keeps that content under
# gen/app/core/, gen/app/usb_device/, gen/app/middlewares_st/ and
# hal_gen/drivers/, because "generated" and "hand written" have to be separable
# by looking at a path.

set -eu

# Taken from gen/app/h7_scope.ioc: MxCube.Version=6.17.0, MxDb.Version=DB.6.0.170,
# ProjectManager.FirmwarePackage=STM32Cube FW_H7 V1.13.0.
#
# The version is the whole point of the pin. A different CubeMX regenerates the
# same peripherals against a different HAL release, which is a driver update
# wearing a no-op costume: the peripheral init still looks right, the diff is
# small, and the HAL underneath changed.
CUBEMX_VERSION_PIN="6.17.0"
FW_PACKAGE_PIN="STM32Cube FW_H7 V1.13.0"

ROOT=$(cd "$(dirname "$0")/.." && pwd)
IOC="$ROOT/gen/app/h7_scope.ioc"
STAGE="$ROOT/build/regen"
CUBEMX_BIN=${CUBEMX_BIN:-}

usage() {
    printf '%s\n' "usage: $0 [--check]"
    exit 2
}

CHECK_ONLY=0
for arg in "$@"; do
    case "$arg" in
        --check) CHECK_ONLY=1 ;;
        -h|--help) usage ;;
        *) usage ;;
    esac
done

if [ ! -f "$IOC" ]; then
    printf 'no .ioc at %s\n' "$IOC" >&2
    exit 1
fi

# ------------------------------------------------------------ pin verification
ioc_version=$(sed -n 's/^MxCube.Version=//p' "$IOC" | head -1)
ioc_package=$(sed -n 's/^ProjectManager.FirmwarePackage=//p' "$IOC" | head -1)

printf 'ioc:      %s\n' "$IOC"
printf 'CubeMX:   %s (pinned %s)\n' "$ioc_version" "$CUBEMX_VERSION_PIN"
printf 'FW pkg:   %s (pinned %s)\n' "$ioc_package" "$FW_PACKAGE_PIN"

status=0
if [ "$ioc_version" != "$CUBEMX_VERSION_PIN" ]; then
    printf 'MISMATCH: the .ioc and this script disagree about the CubeMX version.\n' >&2
    printf '          Decide which one is right before regenerating anything.\n' >&2
    status=1
fi
if [ "$ioc_package" != "$FW_PACKAGE_PIN" ]; then
    printf 'MISMATCH: the .ioc and this script disagree about the firmware package.\n' >&2
    status=1
fi

# The pin is only useful if the tree on disk is what the pin describes. These
# are the three version markers a stale hand edit would move.
hal_version=$(sed -n 's/^#define __STM32H7xx_HAL_VERSION_MAIN *//p;' \
    "$ROOT/hal_gen/drivers/STM32H7xx_HAL_Driver/Inc/stm32h7xx_hal.h" 2>/dev/null | head -1)
printf 'HAL:      vendored tree present: %s\n' "$([ -d "$ROOT/hal_gen/drivers/STM32H7xx_HAL_Driver" ] && echo yes || echo NO)"

if [ "$CHECK_ONLY" -eq 1 ]; then
    printf '\n--check: pin checked, nothing regenerated.\n'
    printf '         The generated file list the manifest must match:\n'
    find "$ROOT/gen/app" -name '*.c' -o -name '*.s' -o -name '*.ld' \
        | sed "s|$ROOT/||" | sort | sed 's/^/           /'
    exit "$status"
fi

[ "$status" -eq 0 ] || {
    printf '\nRefusing to regenerate against a mismatched pin.\n' >&2
    exit 1
}

# ---------------------------------------------------------------- locate CubeMX
if [ -z "$CUBEMX_BIN" ]; then
    for candidate in \
        /Applications/STM32CubeMX.app/Contents/MacOS/STM32CubeMX \
        /Applications/STM32CubeMX.app/Contents/Resources/STM32CubeMX \
        /usr/local/STM32CubeMX/STM32CubeMX \
        /opt/st/STM32CubeMX/STM32CubeMX
    do
        if [ -x "$candidate" ]; then CUBEMX_BIN=$candidate; break; fi
    done
fi
if [ -z "$CUBEMX_BIN" ] && command -v STM32CubeMX >/dev/null 2>&1; then
    CUBEMX_BIN=$(command -v STM32CubeMX)
fi

if [ -z "$CUBEMX_BIN" ] || [ ! -x "$CUBEMX_BIN" ]; then
    cat >&2 <<EOF

STM32CubeMX not found.

This repository vendors the output of CubeMX $CUBEMX_VERSION_PIN ($FW_PACKAGE_PIN)
in gen/ and hal_gen/, so a normal build never needs CubeMX. Regeneration does.

Install STM32CubeMX $CUBEMX_VERSION_PIN from
https://www.st.com/en/development-tools/stm32cubemx.html, or point CUBEMX_BIN
at it, then run this script again.

Nothing was changed.
EOF
    exit 1
fi

printf '\nCubeMX:   %s\n' "$CUBEMX_BIN"

# --------------------------------------------------------------- regenerate
rm -rf "$STAGE"
mkdir -p "$STAGE"

cat > "$STAGE/generate.txt" <<EOF
config load $IOC
project generate
exit
EOF

printf 'staging into %s\n' "$STAGE"
"$CUBEMX_BIN" -q "$STAGE/generate.txt" > "$STAGE/cubemx.log" 2>&1 || {
    printf 'CubeMX failed, see %s\n' "$STAGE/cubemx.log" >&2
    exit 1
}

# Map CubeMX output paths onto this repository's layout.
for pair in \
    "Core:gen/app/core" \
    "USB_DEVICE:gen/app/usb_device" \
    "Middlewares/ST:gen/app/middlewares_st" \
    "Drivers:hal_gen/drivers"
do
    src=${pair%%:*}
    dst=${pair#*:}
    if [ -d "$STAGE/$src" ]; then
        printf 'moving %-16s -> %s\n' "$src" "$dst"
        rm -rf "$ROOT/$dst"
        mkdir -p "$(dirname "$ROOT/$dst")"
        mv "$STAGE/$src" "$ROOT/$dst"
    fi
done
for f in "$STAGE"/startup_*.s "$STAGE"/*.ld; do
    [ -e "$f" ] && mv "$f" "$ROOT/gen/app/$(basename "$f")"
done

# Report drift instead of hiding it. cmake/gen_app.cmake is hand maintained and
# has to be reviewed when the generated file set changes.
printf '\ngenerated sources now present:\n'
find "$ROOT/gen/app" -name '*.c' -o -name '*.s' | sed "s|$ROOT/||" | sort | sed 's/^/  /'

cat <<'EOF'

Regeneration finished. Now do the parts a script must not do for you:

  0. diff gen/app/STM32H753ZITX_FLASH.ld against ld/STM32H753ZITX_FLASH.ld.
     The only expected difference is the .adc_buffer placement attribute
     (: ALIGN(8192)). If the regenerated script changed anything else, read
     that diff before building -- it may be a memory map change.
  1. git status
     expect changes under gen/app/ and hal_gen/ only. Anything under src/,
     cmake/ or ld/ means a hand edit was overwritten -- recover it from git
     before going on, do not re-apply it by hand.
  2. diff the generated source list above against APP_*_SOURCES in
     cmake/gen_app.cmake, and update the manifest by hand if a peripheral
     module appeared or disappeared.
  3. check gen/app/core/inc/stm32h7xx_hal_conf.h for newly enabled modules. A
     module enabled there but missing from the manifest is a link error, not a
     silent gap -- which is the failure mode worth having.
  4. rebuild and record text/data/bss in docs/flash-budget.md §1.

  5. re-run ./tests/host/run.sh (the placement check asserts .adc_buffer is
     NOBITS, 8192 B, at 0x24002000) and ./tests/host/check_config.sh.

  If the HAL version moved, say so in the commit message. A regeneration that
  quietly upgrades the driver is the one thing this pin exists to prevent.
EOF
