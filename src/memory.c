#include "fgbl/memory.h"
#include "fgbl/storage.h"
#include "bytes.h"

#define REG32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define RCC_AHB4ENR REG32(0x580244e0u)
#define RCC_APB4ENR REG32(0x580244f4u)
#define RCC_BKPRAMEN (1u << 28)
#define RCC_RTCAPBEN (1u << 16)
#define PWR_CR1 REG32(0x58024800u)
#define PWR_DBP (1u << 8)
#define BKPS_BASE 0x38800000u
#define RTCB_BASE 0x58004050u

static inline void barrier(void)
{
    __asm__ volatile ("dsb" ::: "memory");
}

/* Change only the selected clock and write permission. The caller owns
 * the backup domain and may already have either bit set. */
static int backup(uint8_t target, uint32_t offset, uint8_t *destination,
                  const uint8_t *source, uint16_t length)
{
    bool rtc = target == FGBL_TARGET_RTCB;
    if (!rtc && target != FGBL_TARGET_BKPS) return 0;
    if (rtc && ((offset | length) & 3u)) return 0;
    volatile uint32_t *clock = rtc ? &RCC_APB4ENR : &RCC_AHB4ENR;
    uint32_t bit = rtc ? RCC_RTCAPBEN : RCC_BKPRAMEN;
    bool gated = !(*clock & bit);
    bool unlock = source && !(PWR_CR1 & PWR_DBP);
    if (gated) *clock |= bit;
    if (unlock) PWR_CR1 |= PWR_DBP;
    (void)*clock;
    if (unlock) (void)PWR_CR1;
    barrier();
    if (rtc) {
        for (unsigned i = 0; i < length; i += 4) {
            if (source) {
                REG32(RTCB_BASE + offset + i) = get_u32(source + i);
            } else {
                uint32_t value = REG32(RTCB_BASE + offset + i);
                for (unsigned j = 0; j < 4; j++)
                    destination[i + j] = (uint8_t)(value >> (8u * j));
            }
        }
    } else {
        volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)(BKPS_BASE + offset);
        for (unsigned i = 0; i < length; i++) {
            if (source) p[i] = source[i];
            else destination[i] = p[i];
        }
    }
    barrier();
    if (unlock) PWR_CR1 &= ~PWR_DBP;
    if (gated) *clock &= ~bit;
    (void)*clock;
    return 1;
}

int fgbl_memory_read(uint8_t target, uint32_t offset, uint8_t *destination, uint16_t length)
{
    if (target != FGBL_TARGET_SRAM) return backup(target, offset, destination, 0, length);
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)offset;
    uintptr_t out = (uintptr_t)destination;
    if (out > offset && out - offset < length) {
        for (unsigned i = length; i; i--) destination[i - 1] = source[i - 1];
    } else {
        for (unsigned i = 0; i < length; i++) destination[i] = source[i];
    }
    return 1;
}

int fgbl_memory_write(uint8_t target, uint32_t offset, const uint8_t *source, uint16_t length)
{
    if (target != FGBL_TARGET_SRAM) return backup(target, offset, 0, source, length);
    /* Readback still needs the original request after the copy. */
    uintptr_t in = (uintptr_t)source;
    if ((in > offset ? in - offset : offset - in) < length) return 0;
    volatile uint8_t *destination = (volatile uint8_t *)(uintptr_t)offset;
    for (unsigned i = 0; i < length; i++) destination[i] = source[i];
    barrier();
    return 1;
}
