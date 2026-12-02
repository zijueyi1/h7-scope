/*
 * Spectrum: window, real FFT, magnitude, peak.
 *
 * Three stages per chunk, all on the DSP task's stack budget:
 *   - Hann window: reduces leakage so a tone lands in one bin instead of five
 *   - arm_rfft_fast_f32: real-input FFT, output interleaved re/im
 *   - arm_cmplx_mag_f32: half spectrum is all that a real input can carry
 *
 * The FFT working arrays stay in cacheable memory. Only the DMA buffer has to be
 * non-cacheable: the CPU both writes and reads these, so the cache is coherent
 * with itself and invalidation would only cost time.
 */

#include "dsp_fft.h"

#include <math.h>
#include <string.h>

#include "arm_math.h"
#include "cmsis_os2.h"

#define kHannSize kFftSize

static float32_t hann_window[kHannSize];
static float32_t fft_input[kFftSize];
static float32_t fft_output[kFftSize];     /* interleaved re/im, as the RFFT emits */
static float32_t fft_magnitudes[kMagBins]; /* real signal: bins above N/2 mirror */
static arm_rfft_fast_instance_f32 fft_inst;

volatile peak_info_t peak_snapshot;

uint16_t  wave_snapshot[kWaveformSamples];
float32_t mag_snapshot[kMagBins];

int dsp_init(void)
{
    if (arm_rfft_fast_init_f32(&fft_inst, kFftSize) != ARM_MATH_SUCCESS) {
        return -1;
    }

    /* Denominator is kHannSize - 1 so the window closes at both ends; using
     * kHannSize instead would leave a step at the last sample. */
    for (int n = 0; n < kHannSize; n++) {
        hann_window[n] = 0.5f * (1.0f - cosf(2.0f * 3.14159265358979f *
                                             (float)n / (float)(kHannSize - 1)));
    }
    return 0;
}

void dsp_process(const uint16_t *samples)
{
    for (int i = 0; i < kFftSize; i++) {
        /* 32768 is mid-scale for the ADC's unsigned 16-bit output: subtracting
         * it makes the signal bipolar, which is what the window expects. */
        fft_input[i] = ((float32_t)samples[i] - 32768.0f) * hann_window[i];
    }
    arm_rfft_fast_f32(&fft_inst, fft_input, fft_output, 0);
    arm_cmplx_mag_f32(fft_output, fft_magnitudes, kMagBins);

    /* In CMSIS-DSP arm_rfft_fast_f32 output, fft_output[0] is DC and
     * fft_output[1] is Nyquist, so fft_magnitudes[0] holds combined DC/Nyquist
     * energy while bin 1 is the lowest AC frequency (1 * fs / N). Skip bin 0
     * explicitly and search bins 1 .. kMagBins - 1. */
    uint32_t best_bin = 1;
    float32_t best_mag = fft_magnitudes[1];
    for (uint32_t i = 1; i < kMagBins; i++) {
        if (fft_magnitudes[i] > best_mag) {
            best_mag = fft_magnitudes[i];
            best_bin = i;
        }
    }

    /* The transmitted waveform is the whole chunk, not the transformed window:
     * the host draws what was sampled, and the FFT only needs its first kFftSize. */
    memcpy(wave_snapshot, samples, kWaveformSamples * sizeof(uint16_t));
    memcpy(mag_snapshot, fft_magnitudes, kMagBins * sizeof(float32_t));

    peak_snapshot.peak_bin = best_bin;
    peak_snapshot.peak_magnitude = best_mag;
    peak_snapshot.timestamp_tick = osKernelGetTickCount();
}
