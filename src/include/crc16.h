/*
 * CRC-16/CCITT-FALSE: polynomial 0x1021, init 0xFFFF, no reflection, no final
 * xor. The parameters are the protocol's, not a preference -- a host
 * implementation must agree bit for bit, so they are not configurable.
 */
#ifndef CRC16_H
#define CRC16_H

#include <stddef.h>
#include <stdint.h>

uint16_t crc16_frame(const uint8_t *data, size_t len);

#endif /* CRC16_H */
