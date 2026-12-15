#ifndef FGBL_SERVICE_H
#define FGBL_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "fgbl/storage.h"

#define FGBL_SERVICE_VERSION_MAJOR 0u
#define FGBL_SERVICE_VERSION_MINOR 17u
#define FGBL_SERVICE_VERSION_PATCH 1u

#define FGBL_SERVICE_REQUEST_ID 0x3c1u
#define FGBL_SERVICE_RESPONSE_ID 0x3c0u
#define FGBL_SERVICE_PACKET_MAX 4095u
#define FGBL_SERVICE_PAYLOAD_MAX 4085u
#define FGBL_SERVICE_TX_FRAMES 16u

enum {
    FGBL_SERVICE_INFO = 0x02,
    FGBL_SERVICE_READ = 0x03,
    FGBL_SERVICE_ERASE = 0x04,
    FGBL_SERVICE_WRITE = 0x05,
    FGBL_SERVICE_RESET = 0x06,
    FGBL_SERVICE_READ_LZ4 = 0x07,
    FGBL_SERVICE_WRITE_LZ4 = 0x08,
    FGBL_SERVICE_SECURITY_INFO = 0x09,
    FGBL_SERVICE_DIAGNOSTICS = 0x0a,
};

enum {
    FGBL_SERVICE_OK = 0x00,
    FGBL_SERVICE_BAD_COMMAND = 0x01,
    FGBL_SERVICE_BAD_LENGTH = 0x02,
    FGBL_SERVICE_BAD_CRC = 0x03,
    FGBL_SERVICE_BAD_VERSION = 0x04,
    FGBL_SERVICE_BAD_TARGET = STORAGE_BAD_TARGET,
    FGBL_SERVICE_RANGE_ERROR = STORAGE_RANGE_ERROR,
    FGBL_SERVICE_READ_FAILURE = STORAGE_READ_FAILURE,
    FGBL_SERVICE_ERASE_FAILURE = STORAGE_ERASE_FAILURE,
    FGBL_SERVICE_WRITE_FAILURE = STORAGE_WRITE_FAILURE,
    FGBL_SERVICE_VERIFY_FAILURE = STORAGE_VERIFY_FAILURE,
    FGBL_SERVICE_DECODE_FAILURE = 0x0c,
};

/* CAN polling requires receive, send, millis and housekeeping.
 * receive returns a positive value for a frame, zero for an empty queue
 * or a negative value on failure. millis counts elapsed milliseconds
 * modulo 2^32. The core calls housekeeping during polls and waits.
 * Keep each call bounded so the core can check timeouts. */
typedef struct {
    int (*receive)(void *context, uint8_t frame[8], uint8_t *length);
    /* Send 1 to FGBL_SERVICE_TX_FRAMES consecutive CAN frames in order.
     * length counts bytes. Each frame takes eight bytes except the last,
     * which takes the remaining one to eight bytes. Return zero only after
     * the controller confirms every frame, or a negative value on failure. */
    int (*send)(void *context, const uint8_t *frames, uint8_t length);
    uint32_t (*millis)(void *context);
    void (*housekeeping)(void *context);
    /* The core calls after_send for a deferred action once transmission
     * of the success reply is confirmed. For FGBL_SERVICE_RESET, reset
     * the device here. Do not call into the session from this callback. */
    void (*after_send)(void *context, uint8_t command);
    void *context;
} FgblServiceIo;

typedef struct {
    uint8_t status;
    uint16_t length;
    bool deferred;
} FgblServiceReply;

/* The handler receives the request payload and writes at most
 * FGBL_SERVICE_PAYLOAD_MAX response bytes. Set deferred to request
 * after_send on successful delivery. */
typedef FgblServiceReply (*FgblServiceHandler)(
    void *context, uint8_t command, const uint8_t *request,
    uint16_t request_length, uint8_t *response);

typedef struct {
    uint8_t request[FGBL_SERVICE_PACKET_MAX];
    uint8_t response[FGBL_SERVICE_PACKET_MAX];
    uint16_t request_length;
    uint16_t expected_length;
    uint8_t next_sequence;
    uint8_t block_count;
    bool receiving;
    uint32_t last_frame_ms;
    uint8_t pending_frame[8];
    uint8_t pending_length;
    bool pending;
    bool active;
    FgblServiceIo io;
    FgblServiceHandler handler;
    void *handler_context;
} FgblService;

/* The session copies io and borrows the callback and handler contexts. */
void fgbl_service_init(FgblService *service, FgblServiceIo io,
                       FgblServiceHandler handler, void *handler_context);

/* Poll for a request and send its reply once complete. The call returns
 * zero on success or idle, or a negative value for reentry, a framing
 * error or a failed transfer. */
int fgbl_service_poll(FgblService *service);

/* The transmitter waits for confirmation of the entire reply before
 * returning zero. Any other result cancels the deferred action. */
typedef int (*FgblTransmit)(void *context, const uint8_t *packet, uint16_t length);

/* Transports that deliver complete packets can submit a request here.
 * The call returns -1 if the session is busy or transmit is missing.
 * Otherwise it returns the transmitter's result or zero for a packet
 * discarded due to its size or magic byte. Both a confirmed reply and
 * a silent discard return zero. Track calls to transmit to distinguish
 * them. */
int fgbl_service_packet(FgblService *service, const uint8_t *packet, uint16_t length,
                        FgblTransmit transmit, void *context);

#endif
