#!/bin/sh
# Reconcile the build configuration against the CubeIDE project it replaces.
#
#   ./tests/host/check_config.sh
#
# The vendor configuration uses a CubeIDE .cproject file, and that file is the
# authority on how this firmware is supposed to compile: target flags,
# preprocessor defines, include paths and linker options. The values below were
# parsed out of it once; this script keeps the CMake build from drifting away
# from them.
#
# Why a script and not a paragraph: a reconciliation written in prose gets read
# once and then silently stops being true. This one runs on demand and can fail.
#
# Two deviations from .cproject are deliberate and documented. They are reported
# as deviations rather than failures, so that an *undocumented* third one cannot
# hide among them: if somebody adds printf_float back, or drops an include path,
# this fails.

set -eu

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TOP="$ROOT/CMakeLists.txt"
MANIFEST="$ROOT/cmake/gen_app.cmake"
TOOLCHAIN="$ROOT/cmake/toolchain-arm-none-eabi.cmake"

fails=0
ok()   { printf 'ok    %s\n' "$1"; }
dev()  { printf 'dev   %s\n' "$1"; }
bad()  { printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); }

# ------------------------------------------------------------------- flags
printf '\n== target flags (match)\n'
for f in '-mcpu=cortex-m7' '-mfpu=fpv5-d16' '-mfloat-abi=hard'; do
    if grep -q -- "$f" "$TOOLCHAIN"; then ok "$f"; else bad "$f missing from the toolchain file"; fi
done
if grep -q -- '-Os -DNDEBUG' "$TOOLCHAIN"; then
    ok "-Os for the release configuration"
else
    bad "-Os is not the release optimisation level"
fi

# ----------------------------------------------------------------- defines
printf '\n== preprocessor defines\n'

# Required: present in .cproject in every configuration and present here.
for d in USE_HAL_DRIVER STM32H753xx; do
    if grep -q "^[[:space:]]*$d[[:space:]]*$" "$TOP"; then
        ok "$d"
    else
        bad "$d is missing from target_compile_definitions"
    fi
done

if grep -q 'CONFIG:Debug>:DEBUG' "$TOP"; then
    ok "DEBUG (Debug preset only, matching the vendor configuration)"
else
    bad "DEBUG is not gated on the Debug configuration"
fi

# Deviations: in .cproject, deliberately absent here. See docs/BUILD-NOTES.md
# section 6.2 for the measurement behind each one.
if grep -q "USE_PWR_LDO_SUPPLY" "$TOP"; then
    bad "USE_PWR_LDO_SUPPLY appeared: update docs/BUILD-NOTES.md 6.2.1 and the baseline, then delete this check"
else
    dev "USE_PWR_LDO_SUPPLY absent (the vendor configuration has it) -- gates an uncalled ExitRun0Mode, +16 B if added, see BUILD-NOTES 6.2.1"
fi

if grep -q "ARM_MATH_CM7" "$TOP"; then
    bad "ARM_MATH_CM7 appeared: update docs/BUILD-NOTES.md 6.2.2, then delete this check"
else
    dev "ARM_MATH_CM7 absent (the vendor configuration has it in Debug only) -- inert in this CMSIS-DSP release, 0 B, see BUILD-NOTES 6.2.2"
fi

# ------------------------------------------------------------------- link
printf '\n== link options\n'
if grep -q -- '-u,_printf_float' "$TOP"; then
    bad "-u _printf_float reappeared: nothing here formats a float; if that changed, rewrite docs/flash-budget.md section 4 first"
else
    dev "-u _printf_float not carried (the vendor configuration has it) -- nothing formats a float, ~10.8 KB saved, see flash-budget section 4"
fi

# ---------------------------------------------------------- include paths
# The 15 include paths in .cproject, mapped onto this tree's layout.
printf '\n== include paths (15)\n'
check_include() {
    if grep -q -- "$2" "$MANIFEST" "$TOP"; then ok "$1"; else bad "$1 ($2 not found)"; fi
}
check_include "Core/Inc"                'core/inc'
check_include "BSP/STM32H7xx_Nucleo"    'BSP/STM32H7xx_Nucleo'
check_include "CMSIS_DSP/Inc"           'CMSIS_DSP/Inc'
check_include "CMSIS/Device/ST/H7xx"    'CMSIS/Device/ST/STM32H7xx/Include'
check_include "CMSIS/Include"           'drivers/CMSIS/Include'
check_include "CMSIS/RTOS2/Include"     'CMSIS/RTOS2/Include'
check_include "HAL_Driver/Inc"          'STM32H7xx_HAL_Driver/Inc'
check_include "HAL_Driver/Inc/Legacy"   'STM32H7xx_HAL_Driver/Inc/Legacy'
check_include "USB CDC/Inc"             'STM32_USB_Device_Library/Class/CDC/Inc'
check_include "USB Core/Inc"            'STM32_USB_Device_Library/Core/Inc'
check_include "FreeRTOS CMSIS_RTOS_V2"  'freertos/Source/CMSIS_RTOS_V2'
check_include "FreeRTOS include"        'freertos/Source/include'
check_include "FreeRTOS portable CM4F"  'freertos/Source/portable/GCC/ARM_CM4F'
check_include "USB_DEVICE/App"          'usb_device/app'
check_include "USB_DEVICE/Target"       'usb_device/target'

printf '\n== library search path\n'
if grep -q 'CMSIS_DSP/Lib' "$TOP"; then
    ok "CMSIS_DSP/Lib as a link directory (-L), matching the vendor configuration"
else
    bad "CMSIS_DSP/Lib is not a link directory"
fi
if grep -q 'arm_cortexM7lfdp_math' "$TOP"; then
    ok "arm_cortexM7lfdp_math (lfdp = little endian, FPU double precision, matches -mfpu=fpv5-d16)"
else
    bad "the CMSIS-DSP prebuilt archive is not linked"
fi

# ------------------------------------------------------------- known traps
printf '\n== known traps\n'
if grep -q 'ARM_CM4F' "$MANIFEST"; then
    ok "FreeRTOS port is portable/GCC/ARM_CM4F, not CM7"
else
    bad "the FreeRTOS port directory is not ARM_CM4F"
fi
if grep -q 'ld/STM32H753ZITX_FLASH.ld' "$TOP"; then
    ok "links ld/, not gen/app/ -- the .adc_buffer ALIGN patch survives regeneration"
else
    bad "the build is linking the unpatched CubeMX linker script"
fi

if [ "$fails" -ne 0 ]; then
    printf '\n%d check(s) failed\n' "$fails"
    exit 1
fi
printf '\nconfiguration reconciled: no undocumented drift from .cproject\n'
