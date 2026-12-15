#ifndef FGBL_FDCAN_H
#define FGBL_FDCAN_H

#include <stdbool.h>
#include <stdint.h>

#include "fgbl/service.h"

/* Identify the timed-out wait for diagnostics before a controller retry. */
enum {
    FGBL_FDCAN_WAIT_CSA = -1,
    FGBL_FDCAN_WAIT_INIT = -2,
    FGBL_FDCAN_WAIT_CCE = -3,
    FGBL_FDCAN_WAIT_READY = -4,
    FGBL_FDCAN_WAIT_TX = -5,
};

/* Supply a 16 MHz kernel clock, enable FDCAN1 and reset it before
 * calling this function. Initialization uses millis and housekeeping.
 * Set internal for an HSI source. Start the session only after this
 * function returns zero. A negative result identifies the timeout. */
int fgbl_fdcan_init(const FgblServiceIo *io, bool internal);

/* Assign this function directly to FgblServiceIo.receive. It returns
 * 1 for a frame, 0 for an empty FIFO or -1 on invalid data or bus-off. */
int fgbl_fdcan_receive(void *context, uint8_t frame[8], uint8_t *length);

/* Wrap this function in FgblServiceIo.send. Pass the FgblServiceIo
 * instance used for millis and housekeeping and keep it alive for the
 * session. Return the driver's result to the core (zero after TX
 * confirmation or a negative error). */
int fgbl_fdcan_send(const FgblServiceIo *io, const uint8_t *frame, uint8_t length);

#endif
