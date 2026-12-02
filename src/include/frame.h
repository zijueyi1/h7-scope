/*
 * Frame assembly. Turns the current snapshots into one fixed-size buffer.
 *
 * The frame is always kFrameTotalBytes: no variable length, no fragmenting, no
 * negotiation. A host that opens the port mid-stream finds a sync pair and a
 * length that matches the buffer it was going to read anyway, which is what
 * makes reconnect work without a handshake.
 */
#ifndef FRAME_H
#define FRAME_H

#include <stdint.h>

/* Assemble the current snapshots into the transmit buffer. Returns the buffer,
 * whose length is always kFrameTotalBytes. */
uint8_t *frame_build(void);

#endif /* FRAME_H */
