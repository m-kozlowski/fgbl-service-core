#include "fgbl/storage.h"

static bool range_ok(uint32_t offset, uint32_t length,
                     uint32_t base, uint32_t size)
{
    return offset >= base && offset - base < size && length <= size - (offset - base);
}

static FgblStorageResult range_status(uint8_t target, uint32_t offset, uint32_t length)
{
    switch (target) {
    case FGBL_TARGET_FGCB:
        return range_ok(offset, length, FGBL_FLASH_BASE, 2u * FGBL_FLASH_BANK_SIZE) ?
               STORAGE_OK : STORAGE_RANGE_ERROR;
    case FGBL_TARGET_SPIN:
        return range_ok(offset, length, 0, 0x1000000u) ?
               STORAGE_OK : STORAGE_RANGE_ERROR;
    case FGBL_TARGET_BKPS:
        return range_ok(offset, length, 0, 0x1000u) ?
               STORAGE_OK : STORAGE_RANGE_ERROR;
    case FGBL_TARGET_SRAM:
        return range_ok(offset, length, FGBL_SRAM_BASE, 0x80000u) ?
               STORAGE_OK : STORAGE_RANGE_ERROR;
    case FGBL_TARGET_RTCB:
        return ((offset | length) & 3u) == 0 && range_ok(offset, length, 0, 0x80u) ?
               STORAGE_OK : STORAGE_RANGE_ERROR;
    default:
        return STORAGE_BAD_TARGET;
    }
}

FgblStorageResult fgbl_read(const FgblStorage *store, uint8_t target,
                            uint32_t offset, uint8_t *data, uint16_t length)
{
    FgblStorageResult status = range_status(target, offset, length);
    if (status != STORAGE_OK) return status;
    if (!length || !data || !store->read ||
        store->read(store->context, target, offset, data, length) <= 0) {
        return STORAGE_READ_FAILURE;
    }
    return STORAGE_OK;
}

static FgblStorageResult verify(const FgblStorage *store, uint8_t target, uint32_t offset,
                                const uint8_t *expected, uint32_t length)
{
    uint8_t block[FGBL_NOR_PAGE_SIZE];
    while (length) {
        uint16_t n = length > sizeof(block) ? sizeof(block) : (uint16_t)length;
        if (store->housekeeping) store->housekeeping(store->context);
        if (fgbl_read(store, target, offset, block, n) != STORAGE_OK) return STORAGE_WRITE_FAILURE;
        for (unsigned i = 0; i < n; i++) {
            if (block[i] != (expected ? expected[i] : 0xffu)) return STORAGE_VERIFY_FAILURE;
        }
        if (expected) expected += n;
        offset += n;
        length -= n;
    }
    return STORAGE_OK;
}

static uint16_t sector_bit(uint32_t address)
{
    return (uint16_t)(1u << ((address - FGBL_FLASH_BASE) / FGBL_FLASH_SECTOR_SIZE));
}

static FgblStorageResult failed(FgblStorage *store, uint8_t target,
                                uint32_t offset, FgblStorageResult result)
{
    if (target == FGBL_TARGET_FGCB) {
        store->failed_sectors |= sector_bit(offset);
    }
    return result;
}

FgblStorageResult fgbl_erase(FgblStorage *store, uint8_t target,
                             uint32_t offset, uint32_t length)
{
    if (target != FGBL_TARGET_FGCB && target != FGBL_TARGET_SPIN) return STORAGE_BAD_TARGET;
    FgblStorageResult status = range_status(target, offset, length);
    if (status != STORAGE_OK) return status;
    if (target == FGBL_TARGET_FGCB) {
        if (length != FGBL_FLASH_SECTOR_SIZE ||
            offset % FGBL_FLASH_SECTOR_SIZE) return STORAGE_RANGE_ERROR;
    } else if ((length != 4096u && length != 65536u) || offset % length) {
        return STORAGE_ERASE_FAILURE;
    }
    if (!store->erase || !store->read) return STORAGE_ERASE_FAILURE;
    if (store->ready && !store->ready(store->context)) return STORAGE_ERASE_FAILURE;
    if (store->erase(store->context, target, offset, length) <= 0 ||
        verify(store, target, offset, 0, length) != STORAGE_OK) {
        return failed(store, target, offset, STORAGE_ERASE_FAILURE);
    }
    if (target == FGBL_TARGET_FGCB) {
        store->failed_sectors &= (uint16_t)~sector_bit(offset);
    }
    return STORAGE_OK;
}

FgblStorageResult fgbl_write_range(uint8_t target, uint32_t offset, uint16_t length)
{
    FgblStorageResult status = range_status(target, offset, length);
    if (status != STORAGE_OK) return status;
    if (!length || (target == FGBL_TARGET_FGCB &&
        (offset | length) % FGBL_FLASH_WORD_SIZE)) {
        return STORAGE_RANGE_ERROR;
    }
    return STORAGE_OK;
}

FgblStorageResult fgbl_write(FgblStorage *store, uint8_t target,
                             uint32_t offset, const uint8_t *data, uint16_t length)
{
    FgblStorageResult status = fgbl_write_range(target, offset, length);
    if (status != STORAGE_OK) return status;
    if (!store->write || !store->read || !data) return STORAGE_WRITE_FAILURE;
    if (target == FGBL_TARGET_FGCB && store->failed_sectors) return STORAGE_WRITE_FAILURE;

    uint32_t unit = target == FGBL_TARGET_FGCB ? FGBL_FLASH_SECTOR_SIZE :
                    target == FGBL_TARGET_SPIN ? FGBL_NOR_PAGE_SIZE : 0;
    while (length) {
        uint32_t left = unit ? unit - offset % unit : length;
        uint16_t n = length < left ? length : (uint16_t)left;
        if (unit && store->ready && !store->ready(store->context)) return STORAGE_WRITE_FAILURE;
        if (store->write(store->context, target, offset, data, n) <= 0) {
            return failed(store, target, offset, STORAGE_WRITE_FAILURE);
        }
        status = verify(store, target, offset, data, n);
        if (status != STORAGE_OK) return failed(store, target, offset, status);
        offset += n;
        data += n;
        length -= n;
    }
    return STORAGE_OK;
}
