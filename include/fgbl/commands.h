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

enum { FGBL_DIAG_QUICK = 0, FGBL_DIAG_START = 1, FGBL_DIAG_CONTINUE = 2 };
enum { FGBL_DIAG_COMPLETE = 0, FGBL_DIAG_CHECKS = 1, FGBL_DIAG_CONTAINER = 2 };
enum {
    FGBL_DIAG_UNCHECKED = 0,
    FGBL_DIAG_OK = 1,
    FGBL_DIAG_INVALID = 2,
    FGBL_DIAG_READ_ERROR = 3,
    FGBL_DIAG_NOT_REQUIRED = 4,
    FGBL_DIAG_NA = 5,
    FGBL_DIAG_MALFORMED = 6,
};

enum { FGBL_DIAG_MANUAL = 5 };
enum {
    FGBL_DIAG_FGBL = 1, FGBL_DIAG_CONF, FGBL_DIAG_APPL,
    FGBL_DIAG_APCX, FGBL_DIAG_FGCB,
};
enum {
    FGBL_DIAG_RETRY_RECOVERED = 1,
    FGBL_DIAG_RETRY_FAILED,
    FGBL_DIAG_RETRY_INTERRUPTED,
};
enum { FGBL_DIAG_CPU_HSI = 1, FGBL_DIAG_CPU_PLL1P = 2 };
enum {
    FGBL_DIAG_FDCAN_HSE = 1,
    FGBL_DIAG_FDCAN_PLL1Q_HSE = 2,
    FGBL_DIAG_FDCAN_PLL1Q_HSI = 3,
    FGBL_DIAG_FDCAN_PLL2Q_HSI = 4,
};
enum {
    FGBL_DIAG_WRITE_READY = 1,
    FGBL_DIAG_WRITE_TIMING = 2,
    FGBL_DIAG_WRITE_VOLTAGE = 3,
    FGBL_DIAG_WRITE_LOW = 4,
    FGBL_DIAG_WRITE_ADC = 5,
    FGBL_DIAG_WRITE_WAIT = 6,
};
enum { FGBL_DIAG_PENDING_NO = 1, FGBL_DIAG_PENDING_YES = 2 };

typedef struct {
    uint8_t operation, error, region, reserved;
    uint32_t address;
} FgblDiagnosticEvent;

typedef struct {
    uint8_t format, reason, target, retry_result;
    FgblDiagnosticEvent failure, retry;
    uint16_t nor_retries, nor_recovered;
    uint32_t reset_flags, boot_count;
    uint16_t failed_sectors, supply_adc;
    uint8_t cpu, fdcan, init_failures, first_timeout, write_gate, pending;
    uint8_t crc[3], rsa[3]; /* FGBL, CONF, APPL */
    uint8_t jedec[3], volume, file, container, staged_target, integrity;
    uint16_t scan_retries, scan_recovered;
    uint8_t remaining, reserved[3];
} FgblDiagnostics;

typedef struct {
    FgblStorage *storage;
    const uint8_t *build_id; /* 16 bytes, zero padded */
    uint8_t *raw_block; /* FGBL_SERVICE_BLOCK_MAX bytes */
    void *compression_state; /* aligned LZ4_stream_t */
    /* Fill the zero-initialized info for each SECURITY_INFO request.
     * Read security_enabled and fgbl_secure from hardware on each call.
     * Use the running bootloader's policy and key digests saved at
     * service entry, even after its flash image has been replaced. */
    void (*security_info)(void *context, FgblSecurityInfo *info);
    /* Preserve the original entry reason and failure records across
     * transport restarts. Include them in every report. FGBL_DIAG_QUICK
     * returns the entry summary without probing storage.
     *
     * FGBL_DIAG_START begins a new scan. FGBL_DIAG_CONTINUE resumes it.
     * Run a bounded set of read-only checks per call. Return false for
     * a continuation without a pending scan. Set remaining to
     * FGBL_DIAG_CHECKS while basic checks are pending, FGBL_DIAG_CONTAINER
     * when only the OTA payload remains or FGBL_DIAG_COMPLETE when done.
     * Keep integrity unchecked until verification finishes.
     *
     * The core sets format and failed_sectors. Leave unavailable fields
     * at their initial values (all bits set for reset_flags, boot_count
     * and supply_adc, zero elsewhere). */
    bool (*diagnostics)(void *context, uint8_t mode, FgblDiagnostics *report);
    void *context;
    /* Optional access check for READ and READ_LZ4 on internal flash.
     * Return false to reply with ReadFailure. Returning true lets the
     * core validate the range and attempt the read. */
    bool (*flash_readable)(uint32_t address, uint16_t length);
} FgblServiceCommands;

/* Pass a pointer to FgblServiceCommands as context. For scans spanning
 * multiple requests, wrap this dispatcher in a handler that sees every
 * command. Preserve a pending scan only for a DIAGNOSTICS request with
 * the single byte FGBL_DIAG_CONTINUE. Cancel it before handling any
 * other request. */
FgblServiceReply fgbl_service_dispatch(
    void *context, uint8_t command, const uint8_t *request,
    uint16_t request_length, uint8_t *response);

#endif
