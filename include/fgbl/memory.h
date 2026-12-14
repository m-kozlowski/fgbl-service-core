#ifndef FGBL_MEMORY_H
#define FGBL_MEMORY_H

#include <stdint.h>

/* The caller validates BKPS, SRAM and RTCB ranges through fgbl/storage.h.
 * Both functions return 1 on success or 0 on failure. AXI SRAM writes
 * require a source buffer disjoint from the destination. */
int fgbl_memory_read(uint8_t target, uint32_t offset, uint8_t *destination, uint16_t length);
int fgbl_memory_write(uint8_t target, uint32_t offset, const uint8_t *source, uint16_t length);

#endif
