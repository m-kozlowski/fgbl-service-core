#ifndef FGBL_CRC_H
#define FGBL_CRC_H

#include <stdint.h>
#include <stddef.h>

uint16_t fgbl_crc16_update(uint16_t crc, const uint8_t *data, size_t size);
uint16_t fgbl_crc16(const uint8_t *data, size_t size);

#endif
