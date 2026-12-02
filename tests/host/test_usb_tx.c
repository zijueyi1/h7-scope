/*
 * Host-side behavioral checks for usb_tx_frame().
 *
 * Links directly against src/link/usb_tx.c with a scripted CDC_Transmit_FS
 * stub and verifies return values, tx_stats counters, pointer/length arguments,
 * and single-attempt drop semantics across USBD_OK, USBD_BUSY, and errors.
 *
 * Build and run:
 *   ./tests/host/run.sh
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "scope_config.h"
#include "usb_tx.h"
#include "usbd_cdc_if.h"

static int failures;
static uint8_t stub_status = USBD_OK;
static uint32_t cdc_calls;
static uint8_t *last_buf;
static uint16_t last_len;

uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len)
{
    cdc_calls++;
    last_buf = Buf;
    last_len = Len;
    return stub_status;
}

static void expect_int(const char *what, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", what, got, want);
        failures++;
    } else {
        printf("ok   %s = %d\n", what, got);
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

static void check_tx_step(const char *label,
                          uint8_t status,
                          const uint8_t *frame,
                          int want_ret,
                          uint32_t want_ok,
                          uint32_t want_drop,
                          uint32_t want_calls)
{
    stub_status = status;
    last_buf = NULL;
    last_len = 0U;

    int ret = usb_tx_frame(frame);
    printf("-- %s\n", label);
    expect_int("return value", ret, want_ret);
    expect_u32("tx_stats.ok", tx_stats.ok, want_ok);
    expect_u32("tx_stats.drop", tx_stats.drop, want_drop);
    expect_u32("CDC_Transmit_FS call count (single attempt)", cdc_calls, want_calls);
    expect_true("CDC_Transmit_FS passed frame pointer", last_buf == frame);
    expect_u32("CDC_Transmit_FS passed kFrameTotalBytes", last_len, kFrameTotalBytes);
}

int main(void)
{
    static const uint8_t frame_a[kFrameTotalBytes] = { 0xAAU, 0x55U, 0x01U };
    static const uint8_t frame_b[kFrameTotalBytes] = { 0xAAU, 0x55U, 0x02U };

    printf("-- initial stats\n");
    expect_u32("initial tx_stats.ok", tx_stats.ok, 0U);
    expect_u32("initial tx_stats.drop", tx_stats.drop, 0U);

    check_tx_step("USBD_OK accepted", USBD_OK, frame_a, 1, 1U, 0U, 1U);
    check_tx_step("USBD_BUSY drops without retry (1)", USBD_BUSY, frame_b, 0, 1U, 1U, 2U);
    check_tx_step("USBD_BUSY drops without retry (2)", USBD_BUSY, frame_a, 0, 1U, 2U, 3U);
    check_tx_step("USBD_OK recovers after busy", USBD_OK, frame_b, 1, 2U, 2U, 4U);
    check_tx_step("USBD_FAIL counted and dropped", USBD_FAIL, frame_a, 0, 2U, 3U, 5U);
    check_tx_step("USBD_EMEM counted and dropped", USBD_EMEM, frame_b, 0, 2U, 4U, 6U);
    check_tx_step("unknown non-OK status dropped", 0xFFU, frame_a, 0, 2U, 5U, 7U);

    static const uint8_t seq_status[] = {
        USBD_OK, USBD_BUSY, USBD_BUSY, USBD_OK, USBD_FAIL, USBD_OK
    };
    static const int seq_want_ret[] = { 1, 0, 0, 1, 0, 1 };
    uint32_t ok_acc = 2U;
    uint32_t drop_acc = 5U;
    uint32_t calls_acc = 7U;

    for (size_t i = 0; i < sizeof(seq_status) / sizeof(seq_status[0]); i++) {
        const uint8_t *buf = (i & 1U) == 0U ? frame_a : frame_b;
        calls_acc++;
        if (seq_want_ret[i] == 1) {
            ok_acc++;
        } else {
            drop_acc++;
        }
        check_tx_step("mixed sequence step",
                      seq_status[i], buf,
                      seq_want_ret[i], ok_acc, drop_acc, calls_acc);
    }

    if (failures) {
        printf("\n%d check(s) failed\n", failures);
        return 1;
    }
    printf("\nall usb_tx checks passed\n");
    return 0;
}
