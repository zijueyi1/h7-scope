/*
 * Capture: the DMA target buffer and the two interrupt hooks.
 *
 * The array's section and alignment attributes are the load-bearing part of this
 * file, not the code around them: .adc_buffer is a NOLOAD section placed at an
 * 8 KB boundary in AXI SRAM, and mem_guard points an MPU region at the same
 * range. Move the array out of that section and DMA writes land in memory the
 * core reads through a stale cache line -- with no compile error.
 */

#include "acq_dma.h"
#include "scope_config.h"

#include "main.h"
#include "cmsis_os2.h"
#include "app_tasks.h"

/* Two counters per buffer wrap: the half-transfer edge and the complete edge.
 * Only the complete one is a wrap; both are edges the capture task cares about. */
static volatile uint32_t half_edges;
static volatile uint32_t wrap_count;

__attribute__((section(".adc_buffer"), aligned(32)))
static uint16_t adc_buf[kAdcBufferSize];

void acq_start(void)
{
    HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, kAdcBufferSize);
}

const uint16_t *acq_chunk(chunk_id_t id)
{
    return (id == kChunkA) ? &adc_buf[0] : &adc_buf[kAdcBufferSize / 2];
}

void acq_report_half(void)
{
    half_edges++;

    /* kChunkA is complete; wake the capture task. */
    if (adcDataSemaphore != NULL) {
        osSemaphoreRelease(adcDataSemaphore);
    }
}

void acq_report_full(void)
{
    wrap_count++;

    /* kChunkB is complete; wake the capture task. */
    if (adcDataSemaphore != NULL) {
        osSemaphoreRelease(adcDataSemaphore);
    }
}

uint32_t acq_wrap_count(void)
{
    return wrap_count;
}
