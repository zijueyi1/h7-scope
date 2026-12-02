/*
 * Sizes and wire-format constants shared by every module.
 *
 * The frame layout is a protocol fact: a host parses it, so a number here is a
 * contract, not a tuning knob. The derivation of the payload size is written out
 * in one place rather than recomputed per module.
 */
#ifndef SCOPE_CONFIG_H
#define SCOPE_CONFIG_H

/* --- sampling ------------------------------------------------------------- */

/* Total DMA buffer. Two halves, each reported by its own transfer-complete
 * interrupt, so the buffer wraps at twice the rate a chunk is consumed. */
#define kAdcBufferSize      4096

/* Samples per reported chunk. Half of kAdcBufferSize by construction: the DMA
 * controller raises half-transfer and transfer-complete, and those two events
 * are the only chunk boundaries this design has. */
#define kWaveformSamples    2048

/* --- spectrum ------------------------------------------------------------- */

/* Real-input FFT length. Only the first kFftSize samples of a chunk are
 * transformed; the chunk is longer so that the transmitted waveform keeps its
 * resolution while the transform stays cheap enough for the interrupt budget. */
#define kFftSize            1024

/* A real FFT of N points yields N/2 usable bins; the rest mirrors. */
#define kMagBins            (kFftSize / 2)

/* --- frame ---------------------------------------------------------------- */

#define kFrameSyncA         0xAA
#define kFrameSyncB         0x55
#define kFrameWaveform      0x01

/* Per-frame metadata: tick, sample rate, peak bin, peak magnitude. Four 32-bit
 * fields, all little endian, all written in native word order. */
#define kPayloadHeaderBytes 16

/* Header + one 16-bit sample per waveform point + one 32-bit float per bin. */
#define kPayloadBytes       (kPayloadHeaderBytes + kWaveformSamples * 2 + kMagBins * 4)

/* Sync pair + type + 16-bit length + crc trailer. */
#define kFrameOverhead      7

#define kFrameTotalBytes    (kFrameOverhead + kPayloadBytes)

#endif /* SCOPE_CONFIG_H */
