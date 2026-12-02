/*
 * Capture: the DMA target and the two interrupt hooks that report on it.
 *
 * The buffer lives in its own linker section and its own MPU region because DMA
 * writes and the Cortex-M7 D-Cache are not coherent. Both halves of that
 * arrangement are visible here: the section attribute on the array, and the
 * region configured in mem_guard. See docs/BUILD-NOTES.md.
 */
#ifndef ACQ_DMA_H
#define ACQ_DMA_H

#include <stdint.h>

/* Which half of the DMA buffer a report refers to. Order matches the hardware
 * event order, not an arbitrary choice. */
typedef enum chunk_id {
    kChunkA = 0,
    kChunkB = 1,
} chunk_id_t;

/* Point the ADC at the buffer and start circular DMA transfers. */
void acq_start(void);

/* First sample of a chunk. Valid for the chunk named by the most recent report;
 * the other chunk is being overwritten by the DMA controller while it is read. */
const uint16_t *acq_chunk(chunk_id_t id);

/* Called from the HAL callbacks, in interrupt context. Wakes the capture task
 * and records the edge, nothing else. */
void acq_report_half(void);
void acq_report_full(void);

/* Number of completed buffer wraps, for the sample-rate estimate. Monotonic,
 * wraps at 2^32 on its own. */
uint32_t acq_wrap_count(void);

#endif /* ACQ_DMA_H */
