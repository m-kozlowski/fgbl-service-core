#include "fgbl/commands.h"
#include "bytes.h"
#include "lz4.h"

#include <stddef.h>

static FgblServiceReply reply(uint8_t status, uint16_t length, bool deferred)
{
    FgblServiceReply result = {status, length, deferred};
    return result;
}

static FgblServiceReply security_reply(const FgblServiceCommands *commands,
                                       const uint8_t *request, uint16_t length,
                                       uint8_t *response)
{
    if (length && (length != 1 || request[0] != FGBL_SECURITY_UNIFIED))
        return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
    if (!commands->security_info) return reply(FGBL_SERVICE_BAD_COMMAND, 0, false);
    FgblSecurityInfo info = {0};
    commands->security_info(commands->context, &info);
    if (info.key_count > 2 || (info.legacy == FGBL_LEGACY_STOCK && info.key_count > 1))
        return reply(FGBL_SERVICE_VERIFY_FAILURE, 0, false);

    uint16_t size = 0;
    response[size++] = info.security_enabled;
    response[size++] = info.fgbl_secure;
    if (length) {
        response[size++] = info.fgbl_signature;
        response[size++] = info.apcx_signature;
        response[size++] = info.ota0006_signature;
        response[size++] = info.allow_fgbl_0005;
        response[size++] = info.allow_fgbl_0006;
    } else if (info.legacy == FGBL_LEGACY_OPENFGBL) {
        response[size++] = info.policy;
    } else {
        response[size++] = info.fgbl_signature == info.apcx_signature ?
                           info.apcx_signature : FGBL_SECURITY_UNKNOWN;
        response[size++] = info.ota0006_signature;
    }
    for (unsigned i = 0; i < info.key_count; i++) {
        if (!info.digests[i]) return reply(FGBL_SERVICE_VERIFY_FAILURE, 0, false);
        for (unsigned j = 0; j < 32; j++) response[size++] = info.digests[i][j];
    }
    return reply(FGBL_SERVICE_OK, size, false);
}

/* The Air11 ABI lays out this fixed-size reply in little-endian order.
 * Copy bytes because the response payload need not be word-aligned. */
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "diagnostics require little-endian fields");
_Static_assert(sizeof(FgblDiagnosticEvent) == 8, "diagnostic event layout");
_Static_assert(offsetof(FgblDiagnostics, reset_flags) == 24, "diagnostic summary layout");
_Static_assert(sizeof(FgblDiagnostics) == 64, "diagnostic report layout");

static FgblServiceReply diagnostics_reply(const FgblServiceCommands *commands,
                                          const uint8_t *request, uint16_t length,
                                          uint8_t *response)
{
    if (length != 1 || request[0] > FGBL_DIAG_CONTINUE) return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
    if (!commands->diagnostics) return reply(FGBL_SERVICE_BAD_COMMAND, 0, false);

    uint8_t mode = request[0];
    FgblDiagnostics report = {
        .reset_flags = UINT32_MAX,
        .boot_count = UINT32_MAX,
        .supply_adc = UINT16_MAX,
    };
    if (!commands->diagnostics(commands->context, mode, &report))
        return reply(FGBL_SERVICE_VERIFY_FAILURE, 0, false);
    report.format = 2;
    report.failed_sectors = commands->storage->failed_sectors;
    uint16_t size = mode == FGBL_DIAG_QUICK ? offsetof(FgblDiagnostics, reset_flags) : sizeof(report);
    const uint8_t *data = (const uint8_t *)&report;
    for (unsigned i = 0; i < size; i++) response[i] = data[i];
    return reply(FGBL_SERVICE_OK, size, false);
}

FgblServiceReply fgbl_service_dispatch(
    void *context, uint8_t command, const uint8_t *request,
    uint16_t request_length, uint8_t *response)
{
    FgblServiceCommands *commands = context;
    FgblStorage *storage = commands->storage;
    uint8_t *raw_block = commands->raw_block;
    uint8_t target;
    uint32_t offset;
    uint32_t length;
    uint8_t status;

    if (command == FGBL_SERVICE_INFO) {
        if (request_length) return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
        response[0] = FGBL_SERVICE_VERSION_MAJOR;
        response[1] = FGBL_SERVICE_VERSION_MINOR;
        response[2] = FGBL_SERVICE_VERSION_PATCH;
        for (unsigned i = 0; i < 16; i++) response[3 + i] = commands->build_id[i];
        return reply(FGBL_SERVICE_OK, 19, false);
    }
    if (command == FGBL_SERVICE_SECURITY_INFO) {
        return security_reply(commands, request, request_length, response);
    }
    if (command == FGBL_SERVICE_DIAGNOSTICS) {
        return diagnostics_reply(commands, request, request_length, response);
    }
    if (command == FGBL_SERVICE_RESET) {
        return request_length == 0 ? reply(FGBL_SERVICE_OK, 0, true) :
               reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
    }
    if (command == FGBL_SERVICE_READ || command == FGBL_SERVICE_READ_LZ4) {
        if (request_length != 7) {
            return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
        }
        target = request[0];
        offset = get_u32(request + 1);
        length = get_u16(request + 5);
        uint32_t max_length = command == FGBL_SERVICE_READ ? FGBL_SERVICE_PAYLOAD_MAX : FGBL_SERVICE_BLOCK_MAX;
        if (length == 0 || length > max_length) {
            return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
        }
        if (target == FGBL_TARGET_FGCB && commands->flash_readable &&
            !commands->flash_readable(offset, (uint16_t)length)) {
            return reply(FGBL_SERVICE_READ_FAILURE, 0, false);
        }
        uint8_t *data = command == FGBL_SERVICE_READ_LZ4 ? raw_block : response;
        status = fgbl_read(storage, target, offset, data, (uint16_t)length);
        if (status != STORAGE_OK) return reply(status, 0, false);
        if (command == FGBL_SERVICE_READ_LZ4) {
            int n = LZ4_compress_fast_extState(commands->compression_state, (const char *)data,
                                                (char *)response + 3, length, length - 1, 1);
            response[0] = n > 0;
            put_u16(response + 1, (uint16_t)length);
            if (n > 0) length = (uint32_t)n;
            else for (uint32_t i = 0; i < length; i++) response[i + 3] = data[i];
            length += 3;
        }
        return reply(FGBL_SERVICE_OK, (uint16_t)length, false);
    }
    if (command != FGBL_SERVICE_ERASE && command != FGBL_SERVICE_WRITE &&
        command != FGBL_SERVICE_WRITE_LZ4) return reply(FGBL_SERVICE_BAD_COMMAND, 0, false);

    bool compressed = command == FGBL_SERVICE_WRITE_LZ4;
    unsigned metadata = compressed ? 7 : 5;
    if (request_length > FGBL_SERVICE_PAYLOAD_MAX ||
        (command == FGBL_SERVICE_ERASE ? request_length != 9 : request_length <= metadata)) {
        return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
    }
    target = request[0];
    offset = get_u32(request + 1);
    if (command == FGBL_SERVICE_ERASE) {
        status = fgbl_erase(storage, target, offset, get_u32(request + 5));
    } else {
        const uint8_t *source = request + 5;
        length = request_length - 5u;
        if (compressed) {
            length = get_u16(request + 5);
            if (!length || length > FGBL_SERVICE_BLOCK_MAX) return reply(FGBL_SERVICE_BAD_LENGTH, 0, false);
            status = fgbl_write_range(target, offset, (uint16_t)length);
            if (status != STORAGE_OK) return reply(status, 0, false);
            if (LZ4_decompress_safe((const char *)request + 7, (char *)raw_block,
                                    request_length - 7, (int)length) != (int)length) {
                return reply(FGBL_SERVICE_DECODE_FAILURE, 0, false);
            }
            source = raw_block;
        }
        status = fgbl_write(storage, target, offset, source, (uint16_t)length);
    }

    return reply(status, 0, false);
}
