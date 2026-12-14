#ifndef FGBL_MEMORY_H
#define FGBL_MEMORY_H

#include <stdint.h>

/* STM32H753 storage driver for ranges validated by fgbl/storage.h. */
int fgbl_memory_read(uint8_t target, uint32_t offset, uint8_t *destination, uint16_t length);
int fgbl_memory_write(uint8_t target, uint32_t offset, const uint8_t *source, uint16_t length);

#endif
