#ifndef FGBL_SERVICE_H
#define FGBL_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "fgbl/storage.h"

#define FGBL_SERVICE_VERSION_MAJOR 0u
#define FGBL_SERVICE_VERSION_MINOR 16u
#define FGBL_SERVICE_VERSION_PATCH 0u

#define FGBL_SERVICE_REQUEST_ID 0x3c1u
#define FGBL_SERVICE_RESPONSE_ID 0x3c0u
#define FGBL_SERVICE_PACKET_MAX 4095u
#define FGBL_SERVICE_PAYLOAD_MAX 4085u

enum {
    FGBL_SERVICE_INFO = 0x02,
    FGBL_SERVICE_READ = 0x03,
    FGBL_SERVICE_ERASE = 0x04,
    FGBL_SERVICE_WRITE = 0x05,
    FGBL_SERVICE_RESET = 0x06,
    FGBL_SERVICE_READ_LZ4 = 0x07,
    FGBL_SERVICE_WRITE_LZ4 = 0x08,
    FGBL_SERVICE_SECURITY_INFO = 0x09,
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

typedef struct {
    int (*receive)(void *context, uint8_t frame[8], uint8_t *length);
    int (*send)(void *context, const uint8_t *frame, uint8_t length);
    uint32_t (*millis)(void *context);
    void (*housekeeping)(void *context);
    void (*after_send)(void *context, uint8_t command);
    void *context;
} FgblServiceIo;

typedef struct {
    uint8_t status;
    uint16_t length;
    bool deferred;
} FgblServiceReply;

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

void fgbl_service_init(FgblService *service, FgblServiceIo io,
                       FgblServiceHandler handler, void *handler_context);
int fgbl_service_poll(FgblService *service);

/* A transport delivers one complete request. Transmit must report final
 * delivery synchronously. A failed transfer cancels the deferred action. */
typedef int (*FgblTransmit)(void *context, const uint8_t *packet, uint16_t length);
int fgbl_service_packet(FgblService *service, const uint8_t *packet, uint16_t length,
                        FgblTransmit transmit, void *context);

#endif
