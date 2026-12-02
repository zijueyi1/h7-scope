set(CMAKE_SYSTEM_NAME               Generic)
set(CMAKE_SYSTEM_PROCESSOR          arm)

set(CMAKE_C_COMPILER_ID GNU)
set(CMAKE_CXX_COMPILER_ID GNU)

# arm-none-eabi-gcc must be on PATH. This tree needs a toolchain that ships
# newlib: without it the first <stdint.h> fails. Homebrew's arm-none-eabi-gcc
# 16.2.0 is such a toolchain.
set(TOOLCHAIN_PREFIX                arm-none-eabi-)

set(CMAKE_C_COMPILER                ${TOOLCHAIN_PREFIX}gcc)
set(CMAKE_ASM_COMPILER              ${CMAKE_C_COMPILER})
set(CMAKE_CXX_COMPILER              ${TOOLCHAIN_PREFIX}g++)
set(CMAKE_LINKER                    ${TOOLCHAIN_PREFIX}g++)
set(CMAKE_OBJCOPY                   ${TOOLCHAIN_PREFIX}objcopy)
set(CMAKE_SIZE                      ${TOOLCHAIN_PREFIX}size)

set(CMAKE_EXECUTABLE_SUFFIX_ASM     ".elf")
set(CMAKE_EXECUTABLE_SUFFIX_C       ".elf")
set(CMAKE_EXECUTABLE_SUFFIX_CXX     ".elf")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# STM32H753ZI: Cortex-M7 with the double precision FPU (fpv5-d16), so the ABI is
# hard float. It must match the vendored CMSIS-DSP archive
# (libarm_cortexM7lfdp_math.a) or the wrong variant of every DSP object is
# picked up -- and that mismatch links fine and fails on target.
set(TARGET_FLAGS "-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard")

# -Wno-missing-field-initializers: every CubeMX peripheral init in gen/ fills a
# designated subset of its config struct and relies on C's zero-init for the
# rest. That is the idiom the generator emits, not a defect, and enumerating
# the fields by hand would break the next regeneration.
set(COMMON_FLAGS "${TARGET_FLAGS} -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fdata-sections -ffunction-sections")

# *_INIT rather than appending to CMAKE_C_FLAGS: a toolchain file is processed
# more than once per configure, and appending to the same variable each time
# duplicates every flag in the command line.
set(CMAKE_C_FLAGS_INIT              "${COMMON_FLAGS}")
set(CMAKE_ASM_FLAGS_INIT            "${COMMON_FLAGS} -x assembler-with-cpp")
set(CMAKE_CXX_FLAGS_INIT            "${COMMON_FLAGS}")

# The FLASH part is 2 MB, but .adc_buffer claims 8 KB of AXI SRAM and the
# interrupt budget is what actually constrains the design, so size still
# decides: MinSizeRel (-Os -DNDEBUG) is the shipped configuration and the one
# docs/flash-budget.md is measured on.
set(CMAKE_C_FLAGS_DEBUG             "-O0 -g3")
set(CMAKE_C_FLAGS_RELEASE           "-Os -g0")
set(CMAKE_C_FLAGS_MINSIZEREL        "-Os -DNDEBUG")
set(CMAKE_ASM_FLAGS_DEBUG           "-g3")
set(CMAKE_ASM_FLAGS_RELEASE         "-g0")
set(CMAKE_ASM_FLAGS_MINSIZEREL      "-DNDEBUG")
set(CMAKE_CXX_FLAGS_DEBUG           "-O0 -g3")
set(CMAKE_CXX_FLAGS_RELEASE         "-Os -g0")
set(CMAKE_CXX_FLAGS_MINSIZEREL      "-Os -DNDEBUG")

# Link flags (linker script, map file, --specs, libraries) are per image and
# live in CMakeLists.txt: this file is shared by every image this repository
# may grow.
