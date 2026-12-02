cmake_minimum_required(VERSION 3.22)

# One firmware image, one configure tree.
#
#   h7_scope -- the capture pipeline: ADC -> DMA -> ring -> FFT -> USB CDC frames
#
# Hand written code lives in src/. Everything under gen/ is STM32CubeMX output
# and everything under hal_gen/ is vendor code it vendors in; both are described
# by cmake/gen_app.cmake and are never globbed, so a regeneration cannot add a
# translation unit to the build without somebody editing a manifest.
#
# Toolchain: cmake/toolchain-arm-none-eabi.cmake, selected by a preset. It is
# not force-included from here so -DCMAKE_TOOLCHAIN_FILE can pick another one.

project(h7_scope LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# A bare `cmake -S . -B build` gets the shipped configuration, not an
# unoptimised one. The budget in docs/flash-budget.md assumes -Os everywhere.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "MinSizeRel" CACHE STRING "Build type" FORCE)
endif()

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

# TARGET_FLAGS arrives from the toolchain file as one string; link options need
# a real list, otherwise the four MCU flags collapse into one invalid argument.
separate_arguments(TARGET_FLAGS_LIST NATIVE_COMMAND "${TARGET_FLAGS}")

set(GEN_APP_DIR     ${CMAKE_SOURCE_DIR}/gen/app)
set(HAL_GEN_DIR     ${CMAKE_SOURCE_DIR}/hal_gen)
set(THIRD_PARTY_DIR ${CMAKE_SOURCE_DIR}/third_party)
set(SRC_DIR         ${CMAKE_SOURCE_DIR}/src)

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_COLOR_DIAGNOSTICS ON)
add_compile_options(-fdiagnostics-color=always)

include(${CMAKE_SOURCE_DIR}/cmake/gen_app.cmake)

add_executable(h7_scope)

target_sources(h7_scope PRIVATE
    ${GEN_APP_SOURCES}
    ${GEN_APP_HAL_SOURCES}
    ${GEN_APP_USB_SOURCES}
    ${GEN_APP_RTOS_SOURCES}
    ${APP_SOURCES}
)

target_include_directories(h7_scope PRIVATE
    ${GEN_APP_INCLUDE_DIRS}
    ${APP_INCLUDE_DIRS}
)

target_compile_definitions(h7_scope PRIVATE
    USE_HAL_DRIVER
    STM32H753xx
    $<$<CONFIG:Debug>:DEBUG>
)

# --- CMSIS-DSP -----------------------------------------------------------------
# Prebuilt cortexM7lfdp (little endian, fpv5, double precision) static library,
# vendored as delivered. It must keep matching -mfpu=fpv5-d16 -mfloat-abi=hard:
# a soft-float build links against the wrong variant of these objects.
target_include_directories(h7_scope PRIVATE ${HAL_GEN_DIR}/drivers/CMSIS_DSP/Inc)
target_link_directories(h7_scope PRIVATE ${HAL_GEN_DIR}/drivers/CMSIS_DSP/Lib)

# --- link ---------------------------------------------------------------------
# ld/ holds our copy of the CubeMX linker script, not gen/app/. The two differ in
# exactly one place -- how .adc_buffer is placed and aligned -- and keeping both
# means a regeneration is a diff against a file that still exists, instead of a
# silent overwrite of a hand edit. tools/regenerate.sh re-applies the patch and
# says so.
set(H7_SCOPE_LD  ${CMAKE_SOURCE_DIR}/ld/STM32H753ZITX_FLASH.ld)
set(H7_SCOPE_MAP ${CMAKE_BINARY_DIR}/h7_scope.map)

if(NOT EXISTS ${H7_SCOPE_LD})
    message(FATAL_ERROR "missing linker script: ${H7_SCOPE_LD}")
endif()

target_link_options(h7_scope PRIVATE
    ${TARGET_FLAGS_LIST}
    --specs=nano.specs
    --specs=nosys.specs
    -Wl,--gc-sections
    -Wl,--print-memory-usage
    -Wl,-Map=${H7_SCOPE_MAP}
    -T ${H7_SCOPE_LD}
)

# syscalls.c brings the newlib stubs this image needs (_sbrk, _write, _close...).
# libnosys is linked first and its weak versions lose to the strong ones.
target_link_libraries(h7_scope PRIVATE
    arm_cortexM7lfdp_math
    -Wl,--start-group
    c
    m
    gcc
    nosys
    -Wl,--end-group
)

# The ELF is the deliverable and the thing arm-none-eabi-size is run on, so it
# lands at build/<preset>/h7_scope.elf with no extra directory level.
set_target_properties(h7_scope PROPERTIES
    OUTPUT_NAME h7_scope
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    LINK_DEPENDS ${H7_SCOPE_LD}
)

add_custom_command(TARGET h7_scope POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:h7_scope> ${CMAKE_BINARY_DIR}/h7_scope.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:h7_scope> ${CMAKE_BINARY_DIR}/h7_scope.bin
    COMMENT "Generating h7_scope.hex and h7_scope.bin"
)
