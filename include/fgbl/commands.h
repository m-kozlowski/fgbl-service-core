#ifndef FGBL_COMMANDS_H
#define FGBL_COMMANDS_H

#include "fgbl/service.h"

#define FGBL_SERVICE_BLOCK_MAX 4080u
#define FGBL_SECURITY_UNIFIED 1u
#define FGBL_SECURITY_UNKNOWN 0xffu
#define FGBL_SECURITY_UNSUPPORTED 2u

enum {
    FGBL_LEGACY_STOCK,
    FGBL_LEGACY_OPENFGBL
};

typedef struct {
    uint8_t security_enabled, fgbl_secure;
    uint8_t fgbl_signature, apcx_signature, ota0006_signature;
    uint8_t allow_fgbl_0005, allow_fgbl_0006;
    /* Each digest points to 32 bytes valid until dispatch returns.
     * The maximum count is one for FGBL_LEGACY_STOCK and two for
     * FGBL_LEGACY_OPENFGBL. */
    uint8_t key_count;
    const uint8_t *digests[2];
    uint8_t legacy, policy;
} FgblSecurityInfo;

typedef struct {
    FgblStorage *storage;
    const uint8_t *build_id; /* 16 bytes, zero padded */
    uint8_t *raw_block; /* FGBL_SERVICE_BLOCK_MAX bytes */
    void *compression_state; /* aligned LZ4_stream_t */
    /* Fill the zero-initialized reply fields for each SECURITY_INFO request. */
    void (*security_info)(void *context, FgblSecurityInfo *info);
    void *context;
    /* Optional access check for READ and READ_LZ4 on internal flash.
     * Return false to reply with ReadFailure. Returning true lets the
     * core validate the range and attempt the read. */
    bool (*flash_readable)(uint32_t address, uint16_t length);
} FgblServiceCommands;

/* Pass a pointer to FgblServiceCommands as the handler context. */
FgblServiceReply fgbl_service_dispatch(
    void *context, uint8_t command, const uint8_t *request,
    uint16_t request_length, uint8_t *response);

#endif
