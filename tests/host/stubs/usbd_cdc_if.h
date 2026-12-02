/* Minimal USB CDC interface stub header for host-side transport unit tests. */
#ifndef HOST_STUB_USBD_CDC_IF_H
#define HOST_STUB_USBD_CDC_IF_H

#include <stdint.h>

enum {
    USBD_OK   = 0U,
    USBD_BUSY = 1U,
    USBD_EMEM = 2U,
    USBD_FAIL = 3U
};

uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len);

#endif /* HOST_STUB_USBD_CDC_IF_H */
