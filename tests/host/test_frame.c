/*
 * Host-side golden wire-frame checks for frame_build().
 *
 * Links directly against src/proto/frame.c and src/proto/crc16.c with
 * deterministic snapshots and verifies all 6167 output bytes, including exact
 * CRC-16 coverage over [type + len + payload] (excluding the two sync bytes).
 *
 * Build and run:
 *   ./tests/host/run.sh
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_tasks.h"
#include "crc16.h"
#include "dsp_fft.h"
#include "frame.h"
#include "scope_config.h"

static int failures;
static uint32_t fake_tick;

volatile uint32_t measured_sample_rate;
volatile peak_info_t peak_snapshot;
uint16_t wave_snapshot[kWaveformSamples];
float32_t mag_snapshot[kMagBins];

uint32_t osKernelGetTickCount(void)
{
    return fake_tick;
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

static void expect_u16(const char *what, uint16_t got, uint16_t want)
{
    if (got != want) {
        printf("FAIL %s: got 0x%04x want 0x%04x\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = 0x%04x\n", what, got);
    }
}

static void expect_u32(const char *what, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %s: got 0x%08x want 0x%08x\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = 0x%08x\n", what, got);
    }
}

static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void write_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void write_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void write_f32_le(uint8_t *p, float32_t v)
{
    uint32_t bits = 0U;
    memcpy(&bits, &v, sizeof(bits));
    write_u32_le(p, bits);
}

static void build_expected_frame(uint8_t *golden,
                                 uint32_t tick,
                                 uint32_t fs,
                                 uint32_t peak_bin,
                                 float32_t peak_mag,
                                 uint16_t expected_crc)
{
    golden[0] = kFrameSyncA;
    golden[1] = kFrameSyncB;
    golden[2] = kFrameWaveform;
    write_u16_le(golden + 3, (uint16_t)kPayloadBytes);

    write_u32_le(golden + 5, tick);
    write_u32_le(golden + 9, fs);
    write_u32_le(golden + 13, peak_bin);
    write_f32_le(golden + 17, peak_mag);

    for (uint32_t i = 0; i < kWaveformSamples; i++) {
        write_u16_le(golden + 21U + 2U * i, wave_snapshot[i]);
    }
    for (uint32_t i = 0; i < kMagBins; i++) {
        write_f32_le(golden + 4117U + 4U * i, mag_snapshot[i]);
    }

    write_u16_le(golden + 6165U, expected_crc);
}

static const uint8_t *verify_golden_case(const char *label,
                                         uint32_t tick,
                                         uint32_t fs,
                                         uint32_t peak_bin,
                                         float32_t peak_mag,
                                         uint16_t expected_crc,
                                         uint16_t sync_included_crc)
{
    uint8_t golden[kFrameTotalBytes];

    fake_tick = tick;
    measured_sample_rate = fs;
    peak_snapshot.peak_bin = peak_bin;
    peak_snapshot.peak_magnitude = peak_mag;
    peak_snapshot.timestamp_tick = tick;

    build_expected_frame(golden, tick, fs, peak_bin, peak_mag, expected_crc);

    const uint8_t *frame = frame_build();
    printf("-- %s\n", label);
    expect_true("frame_build() returns non-NULL", frame != NULL);
    if (frame == NULL) {
        return NULL;
    }

    expect_u16("sync pair [0..1]",
               (uint16_t)(((uint16_t)frame[0] << 8) | frame[1]),
               0xAA55U);
    expect_u16("frame type [2]", frame[2], kFrameWaveform);
    expect_u16("payload length [3..4]", read_u16_le(frame + 3), kPayloadBytes);

    expect_u32("header tick [5..8]", read_u32_le(frame + 5), tick);
    expect_u32("header sample_rate [9..12]", read_u32_le(frame + 9), fs);
    expect_u32("header peak_bin [13..16]", read_u32_le(frame + 13), peak_bin);
    expect_true("header peak_magnitude [17..20] exact",
                memcmp(frame + 17, golden + 17, 4U) == 0);
    expect_true("waveform bytes [21..4116] exact",
                memcmp(frame + 21, golden + 21, kWaveformSamples * sizeof(uint16_t)) == 0);
    expect_true("magnitude bytes [4117..6164] exact",
                memcmp(frame + 4117, golden + 4117, kMagBins * sizeof(float32_t)) == 0);

    uint16_t got_crc = read_u16_le(frame + 6165);
    expect_u16("trailer CRC matches golden constant", got_crc, expected_crc);
    expect_u16("trailer CRC covers [2..6164] (type+len+payload)",
               got_crc, crc16_frame(frame + 2, kFrameTotalBytes - 4U));
    expect_true("trailer CRC excludes sync bytes [0..1]",
                got_crc != sync_included_crc &&
                got_crc != crc16_frame(frame, kFrameTotalBytes - 2U));
    expect_true("full 6167-byte golden frame matches byte-for-byte",
                memcmp(frame, golden, kFrameTotalBytes) == 0);

    return frame;
}

int main(void)
{
    for (uint32_t i = 0; i < kWaveformSamples; i++) {
        wave_snapshot[i] = (uint16_t)((i * 37U + 0x1001U) & 0xFFFFU);
    }
    for (uint32_t i = 0; i < kMagBins; i++) {
        mag_snapshot[i] = (float32_t)(i + 1U) * 0.25f;
    }
    const uint8_t *buf_a = verify_golden_case("golden frame A (6167 bytes)",
                                              0x12345678U, 2352941U, 100U, 42.5f,
                                              0xBAF9U, 0xE965U);

    for (uint32_t i = 0; i < kWaveformSamples; i++) {
        wave_snapshot[i] = (uint16_t)(0xFFFFU - (uint16_t)(i * 19U));
    }
    for (uint32_t i = 0; i < kMagBins; i++) {
        mag_snapshot[i] = (float32_t)(kMagBins - i) * 0.125f;
    }
    const uint8_t *buf_b = verify_golden_case("golden frame B (buffer reuse, 6167 bytes)",
                                              0xCAFEBABEU, 1000000U, 511U, 13.75f,
                                              0x35F2U, 0x666EU);

    expect_true("frame_build() reuses static transmit buffer",
                buf_a != NULL && buf_a == buf_b);

    if (failures) {
        printf("\n%d check(s) failed\n", failures);
        return 1;
    }
    printf("\nall frame checks passed\n");
    return 0;
}
