/*
 * Frame transport over USB CDC.
 *
 * CDC_Transmit_FS is non-blocking: it returns USBD_BUSY while the previous
 * transfer is still in flight (or another non-USBD_OK status on error). Any
 * non-OK status is counted in tx_stats.drop and dropped rather than retried --
 * waiting would stall the task that produces the next frame.
 */

#include "usb_tx.h"

#include "usbd_cdc_if.h"
#include "scope_config.h"

struct tx_stats tx_stats;

int usb_tx_frame(const uint8_t *frame)
{
    uint8_t result = CDC_Transmit_FS((uint8_t *)frame, kFrameTotalBytes);
    if (result == USBD_OK) {
        tx_stats.ok++;
        return 1;
    }
    tx_stats.drop++;
    return 0;
}
