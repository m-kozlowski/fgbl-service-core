#ifndef FGBL_STORAGE_H
#define FGBL_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    FGBL_TARGET_FGCB = 0x01,
    FGBL_TARGET_SPIN = 0x02,
    FGBL_TARGET_BKPS = 0x03,
    FGBL_TARGET_SRAM = 0x04,
    FGBL_TARGET_RTCB = 0x05,
};

/* These values also encode storage errors in service replies. */
typedef enum {
    STORAGE_OK = 0,
    STORAGE_BAD_TARGET = 5,
    STORAGE_RANGE_ERROR = 6,
    STORAGE_READ_FAILURE = 7,
    STORAGE_ERASE_FAILURE = 8,
    STORAGE_WRITE_FAILURE = 9,
    STORAGE_VERIFY_FAILURE = 10
} FgblStorageResult;

#define FGBL_FLASH_BASE 0x08000000u
#define FGBL_SRAM_BASE 0x24000000u
#define FGBL_FLASH_BANK_SIZE 0x100000u
#define FGBL_FLASH_SECTOR_SIZE 0x20000u
#define FGBL_FLASH_WORD_SIZE 32u
#define FGBL_NOR_PAGE_SIZE 256u

/* Route BKPS, SRAM and RTCB requests from read and write to
 * fgbl_memory_read and fgbl_memory_write in fgbl/memory.h.
 * All callbacks returning int use a positive value for success and zero
 * for failure. Do not return negative error codes.
 * A read can cross flash banks and NOR pages. The core splits writes at
 * internal flash sectors or NOR pages. Each erase covers one internal
 * flash sector or one NOR erase block. */
typedef struct {
    int (*read)(void *context, uint8_t target, uint32_t offset,
                uint8_t *destination, uint16_t length);
    int (*erase)(void *context, uint8_t target, uint32_t offset, uint32_t length);
    int (*write)(void *context, uint8_t target, uint32_t offset,
                 const uint8_t *source, uint16_t length);
    /* The updater calls this hook directly to check the full range with
     * the same flash driver and context that will perform the erase.
     * Success means every sector in the range is erasable. The core's
     * single-sector fgbl_erase does not invoke this hook. */
    int (*can_erase_flash)(void *context, uint32_t address, uint32_t length);
    void *context;
    /* Initialize to zero. The core maintains this mask. Preserve it
     * across transport restarts by reusing the same FgblStorage. */
    uint16_t failed_sectors;
    /* Optional bounded work before each read-back block. */
    void (*housekeeping)(void *context);
    /* Optional check before each erase and each flash or NOR write fragment.
     * Returning false refuses the operation and preserves the sector mask. */
    bool (*ready)(void *context);
} FgblStorage;

FgblStorageResult fgbl_read(const FgblStorage *store, uint8_t target,
                            uint32_t offset, uint8_t *data, uint16_t length);
FgblStorageResult fgbl_erase(FgblStorage *store, uint8_t target,
                             uint32_t offset, uint32_t length);
FgblStorageResult fgbl_write(FgblStorage *store, uint8_t target,
                             uint32_t offset, const uint8_t *data, uint16_t length);
FgblStorageResult fgbl_write_range(uint8_t target, uint32_t offset, uint16_t length);

#endif
