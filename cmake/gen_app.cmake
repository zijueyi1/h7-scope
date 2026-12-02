# Generated sources for the h7_scope image.
#
# Everything here is output of STM32CubeMX plus the vendor code it copies in:
#
#   gen/app/     the CubeMX project itself -- peripheral init, the interrupt
#                vectors, the USB device glue, the startup file, the linker
#                script and the .ioc it all came from
#   hal_gen/     CMSIS, the STM32H7 HAL driver, the Nucleo BSP and the prebuilt
#                CMSIS-DSP library
#   third_party/ FreeRTOS and the CMSIS-RTOS2 wrapper
#
# This manifest is hand maintained on purpose. CubeMX cannot write it: it knows
# nothing about this build tree, and a generated manifest would let a
# regeneration change the build silently. When the project is regenerated, run
# `tools/regenerate.sh`, diff the file list it prints against this one, and
# update the lists by hand.
#
# Rule that keeps this honest: a file in gen/ may be edited only inside its
# USER CODE blocks. Everything in hal_gen/ and third_party/ is kept byte-identical
# to the vendor releases so a future update is a replace, not a merge.

set(GEN_APP_INCLUDE_DIRS
    ${GEN_APP_DIR}/core/inc
    ${GEN_APP_DIR}/usb_device/app
    ${GEN_APP_DIR}/usb_device/target
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Core/Inc
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Class/CDC/Inc
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Inc
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Inc/Legacy
    ${HAL_GEN_DIR}/drivers/BSP/STM32H7xx_Nucleo
    ${HAL_GEN_DIR}/drivers/CMSIS/Device/ST/STM32H7xx/Include
    ${HAL_GEN_DIR}/drivers/CMSIS/Include
    ${THIRD_PARTY_DIR}/freertos/Source/include
    ${THIRD_PARTY_DIR}/freertos/Source/CMSIS_RTOS_V2
    ${THIRD_PARTY_DIR}/freertos/Source/portable/GCC/ARM_CM4F
    ${HAL_GEN_DIR}/drivers/CMSIS/RTOS2/Include
)

# The CubeMX application layer: clock tree, peripheral init, vector table, USB
# descriptors, newlib stubs.
set(GEN_APP_SOURCES
    ${GEN_APP_DIR}/core/src/main.c
    ${GEN_APP_DIR}/core/src/freertos.c
    ${GEN_APP_DIR}/core/src/stm32h7xx_it.c
    ${GEN_APP_DIR}/core/src/stm32h7xx_hal_msp.c
    ${GEN_APP_DIR}/core/src/stm32h7xx_hal_timebase_tim.c
    ${GEN_APP_DIR}/core/src/sysmem.c
    ${GEN_APP_DIR}/core/src/syscalls.c
    ${GEN_APP_DIR}/startup_stm32h753zitx.s
)

# HAL modules this image actually calls. Kept in sync by hand with the enabled
# modules in gen/app/core/inc/stm32h7xx_hal_conf.h -- the HAL sources compile to
# nothing without their module macro, so a missing entry here is a link error
# rather than a silent gap.
set(GEN_APP_HAL_SOURCES
    ${GEN_APP_DIR}/core/src/system_stm32h7xx.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_cortex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_gpio.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_mdma.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_flash.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_flash_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_exti.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_adc.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_adc_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pcd.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pcd_ex.c
    ${HAL_GEN_DIR}/drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_ll_usb.c
    ${HAL_GEN_DIR}/drivers/BSP/STM32H7xx_Nucleo/stm32h7xx_nucleo.c
)

# USB device: ST's library (Core + CDC class) plus the CubeMX configured layer.
set(GEN_APP_USB_SOURCES
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Core/Src/usbd_core.c
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Core/Src/usbd_ctlreq.c
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Core/Src/usbd_ioreq.c
    ${GEN_APP_DIR}/middlewares_st/STM32_USB_Device_Library/Class/CDC/Src/usbd_cdc.c
    ${GEN_APP_DIR}/usb_device/target/usbd_conf.c
    ${GEN_APP_DIR}/usb_device/app/usb_device.c
    ${GEN_APP_DIR}/usb_device/app/usbd_desc.c
    ${GEN_APP_DIR}/usb_device/app/usbd_cdc_if.c
)

set(GEN_APP_RTOS_SOURCES
    ${THIRD_PARTY_DIR}/freertos/Source/croutine.c
    ${THIRD_PARTY_DIR}/freertos/Source/event_groups.c
    ${THIRD_PARTY_DIR}/freertos/Source/list.c
    ${THIRD_PARTY_DIR}/freertos/Source/queue.c
    ${THIRD_PARTY_DIR}/freertos/Source/stream_buffer.c
    ${THIRD_PARTY_DIR}/freertos/Source/tasks.c
    ${THIRD_PARTY_DIR}/freertos/Source/timers.c
    ${THIRD_PARTY_DIR}/freertos/Source/CMSIS_RTOS_V2/cmsis_os2.c
    ${THIRD_PARTY_DIR}/freertos/Source/portable/MemMang/heap_4.c
    ${THIRD_PARTY_DIR}/freertos/Source/portable/GCC/ARM_CM4F/port.c
)

# --- hand written -----------------------------------------------------------------
# Listed, not globbed: a new module has to be a deliberate act, not a file that
# happened to land in a directory.

set(APP_INCLUDE_DIRS
    ${SRC_DIR}/include
)

set(APP_SOURCES
    ${SRC_DIR}/capture/acq_dma.c
    ${SRC_DIR}/dsp/dsp_fft.c
    ${SRC_DIR}/proto/frame.c
    ${SRC_DIR}/proto/crc16.c
    ${SRC_DIR}/link/usb_tx.c
    ${SRC_DIR}/mem/mem_guard.c
    ${SRC_DIR}/tasks/app_tasks.c
)
