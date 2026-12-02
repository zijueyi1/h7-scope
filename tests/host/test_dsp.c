/*
 * Host-side DSP regression checks.
 *
 * Links directly against src/dsp/dsp_fft.c with a reference real-DFT
 * implementation matching CMSIS-DSP arm_rfft_fast_f32 bin packing:
 *   pOut[0]     = Re(X[0])        (DC)
 *   pOut[1]     = Re(X[N/2])      (Nyquist)
 *   pOut[2*k]   = Re(X[k])        (1 <= k < N/2)
 *   pOut[2*k+1] = Im(X[k])
 *
 * Verifies that bin 0 (DC/Nyquist) is excluded from peak detection while bin 1
 * (1 * fs / N) through bin kMagBins - 1 are all searched.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dsp_fft.h"
#include "scope_config.h"

#define kPi 3.14159265358979323846

static int failures;
static uint32_t fake_tick = 100U;

uint32_t osKernelGetTickCount(void)
{
    return fake_tick;
}

arm_status arm_rfft_fast_init_f32(arm_rfft_fast_instance_f32 *S, uint16_t fftLen)
{
    if (S == NULL || fftLen != kFftSize) {
        return ARM_MATH_ARGUMENT_ERROR;
    }
    S->fftLenRFFT = fftLen;
    return ARM_MATH_SUCCESS;
}

void arm_rfft_fast_f32(arm_rfft_fast_instance_f32 *S, float32_t *p,
                       float32_t *pOut, uint8_t ifftFlag)
{
    (void)ifftFlag;
    const uint32_t N = S->fftLenRFFT;
    const uint32_t half = N / 2U;

    double dc = 0.0;
    double nyq = 0.0;
    for (uint32_t n = 0; n < N; n++) {
        dc += (double)p[n];
        nyq += ((n & 1U) == 0U ? 1.0 : -1.0) * (double)p[n];
    }
    pOut[0] = (float32_t)dc;
    pOut[1] = (float32_t)nyq;

    for (uint32_t k = 1; k < half; k++) {
        double re = 0.0;
        double im = 0.0;
        double step = 2.0 * kPi * (double)k / (double)N;
        for (uint32_t n = 0; n < N; n++) {
            double angle = step * (double)n;
            re += (double)p[n] * cos(angle);
            im -= (double)p[n] * sin(angle);
        }
        pOut[2U * k]      = (float32_t)re;
        pOut[2U * k + 1U] = (float32_t)im;
    }
}

void arm_cmplx_mag_f32(const float32_t *pSrc, float32_t *pDst, uint32_t numSamples)
{
    for (uint32_t i = 0; i < numSamples; i++) {
        float32_t re = pSrc[2U * i];
        float32_t im = pSrc[2U * i + 1U];
        pDst[i] = sqrtf(re * re + im * im);
    }
}

static void expect_u32(const char *what, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %s: got %u want %u\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = %u\n", what, got);
    }
}

static void expect_true(const char *what, int cond)
{
    if (!cond) {
        printf("FAIL %s\n", what);
        failures++;
    } else {
        printf("ok   %s\n", what);
    }
}

static uint16_t clamp_u16(double v)
{
    if (v < 0.0) {
        return 0U;
    }
    if (v > 65535.0) {
        return 65535U;
    }
    return (uint16_t)(v + 0.5);
}

static void fill_tone_freq(uint16_t *buf, double bin, double amp, double dc_offset, double nyq_amp)
{
    for (uint32_t n = 0; n < kWaveformSamples; n++) {
        double phase = 2.0 * kPi * bin * (double)n / (double)kFftSize;
        double nyq = ((n & 1U) == 0U ? 1.0 : -1.0) * nyq_amp;
        buf[n] = clamp_u16(32768.0 + dc_offset + amp * sin(phase) + nyq);
    }
}

static void fill_tone(uint16_t *buf, uint32_t bin, double amp, double dc_offset, double nyq_amp)
{
    fill_tone_freq(buf, (double)bin, amp, dc_offset, nyq_amp);
}

static void test_bin1_peak_not_skipped(void)
{
    uint16_t samples[kWaveformSamples];
    /* Strong DC offset pushes mag[0] well above bin 1; bin 1 tone must still win. */
    fill_tone(samples, 1U, 10000.0, 12000.0, 0.0);
    fake_tick = 101U;
    dsp_process(samples);

    expect_true("dc energy lands in mag[0] > 1.5 * mag[1]", mag_snapshot[0] > 1.5f * mag_snapshot[1]);
    expect_u32("bin 1 tone peak_bin", peak_snapshot.peak_bin, 1U);
    expect_true("bin 1 peak_magnitude == mag[1]", peak_snapshot.peak_magnitude == mag_snapshot[1]);
    expect_true("bin 1 exceeds bin 2 leakage", mag_snapshot[1] > mag_snapshot[2]);
    expect_u32("timestamp_tick updated", peak_snapshot.timestamp_tick, 101U);
    expect_true("wave_snapshot copied verbatim",
                memcmp(wave_snapshot, samples, sizeof(samples)) == 0);
}

static void test_hann_main_lobe_bin100(void)
{
    uint16_t samples[kWaveformSamples];
    fill_tone(samples, 100U, 10000.0, 0.0, 0.0);
    fake_tick = 150U;
    dsp_process(samples);

    float32_t left_ratio = mag_snapshot[99] / mag_snapshot[100];
    float32_t right_ratio = mag_snapshot[101] / mag_snapshot[100];

    expect_true("bin 100 peak within 100 +/- 1",
                peak_snapshot.peak_bin >= 99U && peak_snapshot.peak_bin <= 101U);
    expect_u32("bin 100 integer tone peak_bin", peak_snapshot.peak_bin, 100U);
    expect_true("bin 100 coherent gain matches 0.25 * N * A",
                mag_snapshot[100] > 2530000.0f && mag_snapshot[100] < 2590000.0f);
    expect_true("Hann left lobe mag[99]/mag[100] ~ 0.50",
                left_ratio > 0.48f && left_ratio < 0.52f);
    expect_true("Hann right lobe mag[101]/mag[100] ~ 0.50",
                right_ratio > 0.48f && right_ratio < 0.52f);
    expect_true("Hann first null mag[98] < 0.01 * mag[100]",
                mag_snapshot[98] < 0.01f * mag_snapshot[100]);
    expect_true("Hann first null mag[102] < 0.01 * mag[100]",
                mag_snapshot[102] < 0.01f * mag_snapshot[100]);
}

static void test_hann_offgrid_leakage_bin100_5(void)
{
    uint16_t samples[kWaveformSamples];
    /* Half-bin tone checks window taper at endpoints: an unwindowed or inverted
     * window hits the frame-boundary discontinuity and leaks broadly past +/-4. */
    fill_tone_freq(samples, 100.5, 10000.0, 0.0, 0.0);
    fake_tick = 151U;
    dsp_process(samples);

    expect_true("bin 100.5 peak within 100..101",
                peak_snapshot.peak_bin == 100U || peak_snapshot.peak_bin == 101U);
    expect_true("bin 100.5 sidelobe rolloff at bin 97 < 0.03 * peak",
                mag_snapshot[97] < 0.03f * peak_snapshot.peak_magnitude);
    expect_true("bin 100.5 sidelobe rolloff at bin 104 < 0.03 * peak",
                mag_snapshot[104] < 0.03f * peak_snapshot.peak_magnitude);
    expect_true("bin 100.5 far leakage at bin 110 < 0.005 * peak",
                mag_snapshot[110] < 0.005f * peak_snapshot.peak_magnitude);
}

static void test_midband_peak(void)
{
    uint16_t samples[kWaveformSamples];
    fill_tone(samples, 17U, 12000.0, 10000.0, 0.0);
    fake_tick = 202U;
    dsp_process(samples);

    expect_u32("bin 17 tone peak_bin", peak_snapshot.peak_bin, 17U);
    expect_true("bin 17 peak_magnitude == mag[17]",
                peak_snapshot.peak_magnitude == mag_snapshot[17]);
    expect_u32("timestamp_tick updated", peak_snapshot.timestamp_tick, 202U);
}

static void test_upper_bin_and_nyquist_excluded(void)
{
    uint16_t samples[kWaveformSamples];
    /* Nyquist packs into fft_output[1] -> mag[0], which must be skipped while
     * bin (kMagBins - 1) = 511 is still detected. */
    fill_tone(samples, kMagBins - 1U, 10000.0, 0.0, 14000.0);
    fake_tick = 303U;
    dsp_process(samples);

    expect_true("nyquist energy lands in mag[0] > mag[511]",
                mag_snapshot[0] > mag_snapshot[kMagBins - 1U]);
    expect_u32("bin 511 tone peak_bin", peak_snapshot.peak_bin, kMagBins - 1U);
    expect_true("bin 511 peak_magnitude == mag[511]",
                peak_snapshot.peak_magnitude == mag_snapshot[kMagBins - 1U]);
}

static void test_flat_midscale(void)
{
    uint16_t samples[kWaveformSamples];
    for (uint32_t n = 0; n < kWaveformSamples; n++) {
        samples[n] = 32768U;
    }
    fake_tick = 404U;
    dsp_process(samples);

    expect_u32("flat midscale peak_bin", peak_snapshot.peak_bin, 1U);
    expect_true("flat midscale peak_magnitude == 0", peak_snapshot.peak_magnitude == 0.0f);
}

int main(void)
{
    printf("-- dsp init\n");
    expect_u32("dsp_init()", (uint32_t)(dsp_init() == 0), 1U);

    printf("-- bin 1 peak (with DC offset)\n");
    test_bin1_peak_not_skipped();

    printf("-- Hann main-lobe ratio (bin 100)\n");
    test_hann_main_lobe_bin100();

    printf("-- Hann off-grid leakage (bin 100.5)\n");
    test_hann_offgrid_leakage_bin100_5();

    printf("-- midband peak (bin 17)\n");
    test_midband_peak();

    printf("-- upper bin peak (bin 511, Nyquist excluded)\n");
    test_upper_bin_and_nyquist_excluded();

    printf("-- flat midscale\n");
    test_flat_midscale();

    if (failures) {
        printf("\n%d check(s) failed\n", failures);
        return 1;
    }
    printf("\nall dsp checks passed\n");
    return 0;
}
