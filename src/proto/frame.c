/*
 * Frame assembly.
 *
 * One frame, always kFrameTotalBytes, no negotiation:
 *
 *   offset  size  field
 *   0       1     sync A        (kFrameSyncA)
 *   1       1     sync B        (kFrameSyncB)
 *   2       1     type          (kFrameWaveform)
 *   3       2     payload length, little endian
 *   5       16    payload header: tick, sample rate, peak bin, peak magnitude
 *   21      4096  waveform, kWaveformSamples unsigned 16-bit little endian
 *   4117    2048  magnitudes, kMagBins float32 little endian
 *   6165    2     crc16 over [type .. last payload byte], little endian
 *
 * The CRC deliberately covers the type and length fields but not the sync pair:
 * the sync is what finds the start of a frame, so a frame whose sync is damaged
 * has already been rejected by the parser and never reaches a CRC check.
 */

#include "frame.h"

#include <string.h>

#include "cmsis_os2.h"
#include "dsp_fft.h"
#include "app_tasks.h"
#include "crc16.h"
#include "scope_config.h"

static uint8_t tx_frame[kFrameTotalBytes];

uint8_t *frame_build(void)
{
    uint8_t *p = tx_frame;

    /* Sync + header */
    *p++ = kFrameSyncA;
    *p++ = kFrameSyncB;
    *p++ = kFrameWaveform;
    *p++ = (uint8_t)(kPayloadBytes & 0xFF);
    *p++ = (uint8_t)((kPayloadBytes >> 8) & 0xFF);

    /* Payload: 16-byte header */
    uint8_t *crc_start = p - 3;      /* type + length */
    uint32_t tick = osKernelGetTickCount();
    uint32_t fs = measured_sample_rate;
    uint32_t pbin = peak_snapshot.peak_bin;
    float32_t pmag = peak_snapshot.peak_magnitude;

    memcpy(p, &tick, 4);   p += 4;
    memcpy(p, &fs,   4);   p += 4;
    memcpy(p, &pbin, 4);   p += 4;
    memcpy(p, &pmag, 4);   p += 4;

    /* Payload: waveform samples */
    memcpy(p, wave_snapshot, kWaveformSamples * sizeof(uint16_t));
    p += kWaveformSamples * sizeof(uint16_t);

    /* Payload: magnitudes */
    memcpy(p, mag_snapshot, kMagBins * sizeof(float32_t));
    p += kMagBins * sizeof(float32_t);

    /* CRC over [type + length + payload] */
    size_t crc_len = (size_t)(p - crc_start);
    uint16_t crc = crc16_frame(crc_start, crc_len);
    *p++ = (uint8_t)(crc & 0xFF);
    *p++ = (uint8_t)((crc >> 8) & 0xFF);

    return tx_frame;
}
