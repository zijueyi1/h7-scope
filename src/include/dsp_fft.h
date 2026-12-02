/*
 * Spectrum: window, real FFT, magnitude, peak.
 *
 * Operates on one chunk at a time and publishes a snapshot. There is no state
 * that survives a call except the FFT instance and the window table, both built
 * once at start-up.
 */
#ifndef DSP_FFT_H
#define DSP_FFT_H

#include <stdint.h>

#include "arm_math.h"   /* float32_t; CMSIS-DSP is the reason it exists here */
#include "scope_config.h"

/* Peak of the magnitude spectrum, published for the frame header. */
typedef struct {
    uint32_t  peak_bin;
    float32_t peak_magnitude;
    uint32_t  timestamp_tick;
} peak_info_t;

/* The most recent results. Read by the frame emitter, written by the DSP task.
 * Single writer, and the reader tolerates a torn read: a frame carrying a
 * peak from the previous transform is still a valid frame, and serialising
 * this would put a mutex on the path that produces every frame. */
extern volatile peak_info_t peak_snapshot;

/* Waveform values as transmitted, and the half spectrum as transmitted. */
extern uint16_t  wave_snapshot[kWaveformSamples];
extern float32_t mag_snapshot[kMagBins];

/* Build the window table and initialise the FFT instance. Returns 0 on success,
 * non-zero if CMSIS-DSP rejected the length. */
int dsp_init(void);

/* Window one chunk, transform it, update the three snapshots above. */
void dsp_process(const uint16_t *samples);

#endif /* DSP_FFT_H */
