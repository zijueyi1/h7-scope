/*
 * CRC-16/CCITT-FALSE. Polynomial 0x1021, initial value 0xFFFF, no input or output
 * reflection, no final xor.
 *
 * Bitwise, not table driven. A table would be faster and smaller in code size,
 * but the host implementation, the test vectors and this function have to agree
 * bit for bit forever, and a bitwise loop is the version that can be checked
 * against the definition by reading it. If this ever needs to be faster, it
 * becomes a table in its own commit with vectors regenerated on both sides.
 */

#include "crc16.h"

uint16_t crc16_frame(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= ((uint16_t)data[i]) << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}
