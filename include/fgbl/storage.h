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

/* Shared with the CAN v2 status encoding. */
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

/* Drivers operate on a single bank/page at a time and return positive on success. */
typedef struct {
    int (*read)(void *context, uint8_t target, uint32_t offset,
                uint8_t *destination, uint16_t length);
    int (*erase)(void *context, uint8_t target, uint32_t offset, uint32_t length);
    int (*write)(void *context, uint8_t target, uint32_t offset,
                 const uint8_t *source, uint16_t length);
    /* Check the complete internal flash range before a multi-sector erase. */
    int (*can_erase_flash)(void *context, uint32_t address, uint32_t length);
    void *context;
    uint16_t failed_sectors;
    /* Optional bounded work between operations, using the driver context. */
    void (*housekeeping)(void *context);
    /* Refusing an operation before it starts preserves the sector mask. */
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
