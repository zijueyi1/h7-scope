/*
 * Memory guard: one MPU region that takes the DMA buffer out of the D-Cache.
 *
 * The buffer is written continuously by DMA and read once per chunk by the CPU.
 * Two ways to make that coherent:
 *
 *   - clean/invalidate around every access: the cache stays useful, but the
 *     boundary must be exactly right on both sides, and getting it wrong on
 *     either side reintroduces the bug with no symptom other than wrong samples
 *   - mark the region non-cacheable: the CPU loses cache on accesses it makes
 *     rarely anyway, and there is no boundary to get wrong
 *
 * This takes the second. The buffer is 8 KB of AXI SRAM, touched once per chunk
 * by a memcpy out of it; the D-Cache earns its keep on the code and the FFT
 * working arrays, not here.
 *
 * Must run before SCB_EnableDCache(). Configuring the region afterwards leaves
 * the lines already cached in place, and they are exactly the stale lines this is
 * meant to prevent.
 */

#include "mem_guard.h"

#include "main.h"

/* Exported by the linker script: the first and last address of the section that
 * holds the DMA buffer. Using the symbol rather than the array's address keeps
 * this file independent of which module owns the array, and keeps the region
 * and the section impossible to configure differently. */
extern uint32_t _sadc_buffer;

void mem_guard_init(void)
{
    MPU_Region_InitTypeDef mpu = {0};

    HAL_MPU_Disable();

    mpu.Enable           = MPU_REGION_ENABLE;
    mpu.Number           = MPU_REGION_NUMBER0;
    mpu.BaseAddress      = (uint32_t)&_sadc_buffer;
    /* Must match the linker script's ALIGN(8192): an 8 KB region starting at an
     * 8 KB aligned address covers exactly the buffer and nothing else. A smaller
     * region would leave part of the buffer cacheable, which is the bug, and a
     * larger one would take unrelated objects out of the cache. */
    mpu.Size             = MPU_REGION_SIZE_8KB;
    mpu.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpu.IsBufferable     = MPU_ACCESS_BUFFERABLE;
    mpu.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    mpu.IsShareable      = MPU_ACCESS_SHAREABLE;
    mpu.TypeExtField     = MPU_TEX_LEVEL0;
    mpu.SubRegionDisable = 0x00;
    mpu.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;

    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}
