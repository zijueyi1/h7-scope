/*
 * Memory guard: makes the DMA target invisible to the D-Cache.
 *
 * Chosen over clean/invalidate because the buffer is written continuously by DMA
 * and read once per chunk: invalidating before every read and cleaning after
 * every write costs two cache maintenance operations per chunk on the hot path,
 * and getting either boundary wrong reintroduces the stale-read bug silently.
 * Marking the region non-cacheable costs bandwidth on accesses the CPU makes
 * rarely, and cannot be got wrong once it is set.
 *
 * Must run before the D-Cache is enabled.
 */
#ifndef MEM_GUARD_H
#define MEM_GUARD_H

void mem_guard_init(void);

#endif /* MEM_GUARD_H */
