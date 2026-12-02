/*
 * Frame transport over USB CDC.
 *
 * CDC_Transmit_FS is non-blocking and returns busy while the previous transfer
 * is still in flight. That is a normal answer, not an error: the frame is
 * dropped and counted, because waiting for the link would stall the task that
 * produces the next one.
 */
#ifndef USB_TX_H
#define USB_TX_H

#include <stdint.h>

struct tx_stats {
    volatile uint32_t ok;    /* frames handed to the driver without a refusal */
    volatile uint32_t drop;  /* frames dropped on non-USBD_OK status (busy/error) */
};

extern struct tx_stats tx_stats;

/* Queue one frame of kFrameTotalBytes. Returns 1 if accepted, 0 if dropped. */
int usb_tx_frame(const uint8_t *frame);

#endif /* USB_TX_H */
