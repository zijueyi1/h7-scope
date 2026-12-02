/*
 * Host-side protocol checks.
 *
 * These run on the build machine, not on the target: the frame layout and the
 * CRC are the two things a module edit can break without any compiler noticing,
 * and the only way to know is to compare bytes.
 *
 * Build and run:
 *   ./tests/host/run.sh
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "crc16.h"
#include "scope_config.h"

static int failures;

static void expect_u16(const char *what, uint16_t got, uint16_t want)
{
    if (got != want) {
        printf("FAIL %s: got %04x want %04x\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = %04x\n", what, got);
    }
}

static void expect_int(const char *what, long got, long want)
{
    if (got != want) {
        printf("FAIL %s: got %ld want %ld\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = %ld\n", what, got);
    }
}

/* CRC-16/CCITT-FALSE known answers. The 0x29b1 entry for "123456789" is the
 * standard check value for these parameters; if it changes, the polynomial,
 * the init value, the reflection or the final xor changed, and every host
 * implementation in the world now disagrees with this firmware. */
static void test_crc_vectors(void)
{
    uint8_t seq[256];
    for (int i = 0; i < 256; i++) seq[i] = (uint8_t)i;

    expect_u16("crc16(\"\")",         crc16_frame((const uint8_t *)"", 0),                     0xffff);
    expect_u16("crc16(\"A\")",        crc16_frame((const uint8_t *)"A", 1),                    0xb915);
    expect_u16("crc16(\"123456789\")",crc16_frame((const uint8_t *)"123456789", 9),            0x29b1);
    expect_u16("crc16(0x00..0xff)",   crc16_frame(seq, 256),                                   0x3fbd);
}

static void test_frame_sizes(void)
{
    /* The length is the product of four decisions; if any of them moves, the
     * host parser has to move with it, so the arithmetic is asserted rather than
     * left implicit in a macro expansion. */
    expect_int("payload header bytes", kPayloadHeaderBytes, 16);
    expect_int("waveform samples",     kWaveformSamples, 2048);
    expect_int("magnitude bins",       kMagBins, 512);
    expect_int("payload bytes",        kPayloadBytes, 16 + 2048 * 2 + 512 * 4);
    expect_int("frame overhead",       kFrameOverhead, 7);
    expect_int("frame total bytes",    kFrameTotalBytes, 6167);
}

int main(void)
{
    printf("-- crc vectors\n");
    test_crc_vectors();
    printf("-- frame sizes\n");
    test_frame_sizes();

    if (failures) {
        printf("\n%d check(s) failed\n", failures);
        return 1;
    }
    printf("\nall checks passed\n");
    return 0;
}
