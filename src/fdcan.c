#include "fgbl/fdcan.h"
#include "bytes.h"

/* STM32H753 FDCAN1 and the Air11 PA11/PA12 pin pair. */
#define REG32(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define RCC_AHB4ENR    REG32(0x580244e0u)
#define GPIOA_MODER    REG32(0x58020000u)
#define GPIOA_OTYPER   REG32(0x58020004u)
#define GPIOA_OSPEEDR  REG32(0x58020008u)
#define GPIOA_PUPDR    REG32(0x5802000cu)
#define GPIOA_AFRH     REG32(0x58020024u)

#define CAN1(offset)   REG32(0x4000a000u + (offset))
#define TEST           CAN1(0x010u)
#define CCCR           CAN1(0x018u)
#define NBTP           CAN1(0x01cu)
#define PSR            CAN1(0x044u)
#define IR             CAN1(0x050u)
#define IE             CAN1(0x054u)
#define ILE            CAN1(0x05cu)
#define GFC            CAN1(0x080u)
#define SIDFC          CAN1(0x084u)
#define XIDFC          CAN1(0x088u)
#define RXF0C          CAN1(0x0a0u)
#define RXF0S          CAN1(0x0a4u)
#define RXF0A          CAN1(0x0a8u)
#define RXBC           CAN1(0x0acu)
#define RXF1C          CAN1(0x0b0u)
#define RXESC          CAN1(0x0bcu)
#define TXBC           CAN1(0x0c0u)
#define TXFQS          CAN1(0x0c4u)
#define TXESC          CAN1(0x0c8u)
#define TXBRP          CAN1(0x0ccu)
#define TXBAR          CAN1(0x0d0u)
#define TXBCR          CAN1(0x0d4u)
#define TXBTO          CAN1(0x0d8u)
#define TXEFC          CAN1(0x0f0u)
#define CCU_CCFG       REG32(0x4000a804u)

#define CCCR_INIT (1u << 0)
#define CCCR_CCE  (1u << 1)
#define CCCR_CSA  (1u << 3)
#define CCCR_CSR  (1u << 4)
#define PSR_BO    (1u << 7)

/* Use FIFO order for frames sharing one CAN ID. Each element uses
 * two header words and eight bytes of data. */
#define MESSAGE_RAM ((volatile uint32_t *)(uintptr_t)0x4000ac00u)
#define RX_ELEMENTS 64u
#define TX_WORD (1u + RX_ELEMENTS * 4u)
#define RAM_WORDS (TX_WORD + FGBL_SERVICE_TX_FRAMES * 4u)
#define TXFQS_TFFL 0x3fu

static inline void barrier(void)
{
    __asm__ volatile ("dsb sy" ::: "memory");
}

static bool wait_bit(const FgblServiceIo *io, volatile uint32_t *reg,
                     uint32_t mask, uint32_t expected)
{
    uint32_t start = io->millis(io->context);
    while ((*reg & mask) != expected) {
        if (io->millis(io->context) - start >= 1000u) return false;
        io->housekeeping(io->context);
    }
    return true;
}

static void configure_pins(void)
{
    const uint32_t mode_mask = (3u << 22) | (3u << 24);
    RCC_AHB4ENR |= 1u;
    (void)RCC_AHB4ENR;
    GPIOA_MODER = (GPIOA_MODER & ~mode_mask) | (2u << 22) | (2u << 24);
    GPIOA_OTYPER &= ~((1u << 11) | (1u << 12));
    GPIOA_OSPEEDR &= ~mode_mask;
    GPIOA_PUPDR &= ~mode_mask;
    GPIOA_AFRH = (GPIOA_AFRH & ~((15u << 12) | (15u << 16))) | (9u << 12) | (9u << 16);
    barrier();
}

int fgbl_fdcan_init(const FgblServiceIo *io, bool internal)
{
    configure_pins();
    CCCR &= ~CCCR_CSR;
    if (!wait_bit(io, &CCCR, CCCR_CSA, 0)) return FGBL_FDCAN_WAIT_CSA;
    CCCR |= CCCR_INIT;
    if (!wait_bit(io, &CCCR, CCCR_INIT, CCCR_INIT)) return FGBL_FDCAN_WAIT_INIT;
    CCCR |= CCCR_CCE;
    if (!wait_bit(io, &CCCR, CCCR_CCE, CCCR_CCE)) return FGBL_FDCAN_WAIT_CCE;

    CCU_CCFG = 0x444u;
    CCCR = CCCR_INIT | CCCR_CCE;
    TEST &= ~(1u << 4);
    /* 1 Mbit/s at 16 MHz. Allow more resynchronization on HSI. */
    NBTP = internal ? (3u << 25) | (10u << 8) | 3u : (1u << 25) | (12u << 8) | 1u;

    for (unsigned i = 0; i < RAM_WORDS; i++) MESSAGE_RAM[i] = 0;
    SIDFC = 1u << 16;
    XIDFC = 4u;
    RXF0C = 4u | (RX_ELEMENTS << 16);
    RXF1C = TX_WORD * 4u;
    RXBC = TX_WORD * 4u;
    TXEFC = TX_WORD * 4u;
    TXBC = (TX_WORD * 4u) | (FGBL_SERVICE_TX_FRAMES << 24);
    RXESC = 0;
    TXESC = 0;
    MESSAGE_RAM[0] = 0x88000000u | (FGBL_SERVICE_REQUEST_ID << 16) | 0x7ffu;
    GFC = 0x2bu;
    IE = 0;
    ILE = 0;
    IR = 0xffffffffu;
    barrier();
    CCCR &= ~CCCR_INIT;
    return wait_bit(io, &CCCR, CCCR_INIT, 0) ? 0 : FGBL_FDCAN_WAIT_READY;
}

int fgbl_fdcan_receive(void *context, uint8_t frame[8], uint8_t *length)
{
    (void)context;
    if (PSR & PSR_BO) {
        CCCR &= ~CCCR_INIT;
        return -1;
    }
    uint32_t status = RXF0S;
    if ((status & 0x7fu) == 0) return 0;
    uint32_t index = (status >> 8) & 0x3fu;
    volatile uint32_t *element = MESSAGE_RAM + 1u + index * 4u;
    uint32_t header = element[0];
    uint32_t control = element[1];
    uint32_t dlc = (control >> 16) & 15u;
    bool valid = ((header >> 18) & 0x7ffu) == FGBL_SERVICE_REQUEST_ID &&
                 (header & 0x60000000u) == 0 &&
                 (control & 0x00300000u) == 0 && dlc <= 8u;
    if (valid) {
        uint32_t first = element[2];
        uint32_t second = element[3];
        for (uint32_t i = 0; i < dlc; i++) {
            frame[i] = (uint8_t)((i < 4u ? first : second) >> (8u * (i & 3u)));
        }
        *length = (uint8_t)dlc;
    }
    RXF0A = index;
    return valid ? 1 : -1;
}

static void store_frame(uint32_t slot, const uint8_t *frame, uint8_t length)
{
    /* Only aligned 32-bit accesses are valid in message RAM. */
    volatile uint32_t *element = MESSAGE_RAM + TX_WORD + slot * 4u;
    element[0] = FGBL_SERVICE_RESPONSE_ID << 18;
    element[1] = (uint32_t)length << 16;
    if (length == 8u) {
        element[2] = get_u32(frame);
        element[3] = get_u32(frame + 4);
    } else {
        uint8_t padded[8] = {0};
        for (uint8_t i = 0; i < length; i++) padded[i] = frame[i];
        element[2] = get_u32(padded);
        element[3] = get_u32(padded + 4);
    }
}

int fgbl_fdcan_send(const FgblServiceIo *io, const uint8_t *frames, uint8_t length)
{
    if (!length || length > 8u * FGBL_SERVICE_TX_FRAMES) return -1;
    /* A timed-out add or cancellation can still be in progress while
     * the FIFO reports all slots free. */
    if (!wait_bit(io, &TXBAR, UINT32_MAX, 0) || !wait_bit(io, &TXBCR, UINT32_MAX, 0) ||
        !wait_bit(io, &TXFQS, TXFQS_TFFL, FGBL_SERVICE_TX_FRAMES)) {
        return FGBL_FDCAN_WAIT_TX;
    }

    uint32_t slot = (TXFQS >> 16) & 0x1fu;
    if (slot >= FGBL_SERVICE_TX_FRAMES) return -1;
    uint32_t mask = 0;
    while (length) {
        uint8_t dlc = length > 8u ? 8u : length;
        store_frame(slot, frames, dlc);
        mask |= 1u << slot;
        slot = (slot + 1u) % FGBL_SERVICE_TX_FRAMES;
        frames += dlc;
        length -= dlc;
    }
    barrier();
    TXBAR = mask;
    /* A running TX scan can delay acceptance. Wait for the add request
     * before checking pending bits and confirmations from this batch. */
    bool done = wait_bit(io, &TXBAR, mask, 0) && wait_bit(io, &TXBRP, mask, 0);
    if (!done || (TXBTO & mask) != mask) {
        TXBCR = mask;
        return done ? -1 : FGBL_FDCAN_WAIT_TX;
    }
    return 0;
}
