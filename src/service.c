#include "fgbl/service.h"
#include "bytes.h"

#include "fgbl/crc.h"

/* A full block of consecutive frames fits in FDCAN RX FIFO0. */
#define ISOTP_RX_BLOCK_SIZE 64u

uint16_t fgbl_crc16_update(uint16_t crc, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        /* Fold one byte with x^16 + x^12 + x^5 + 1 (MSB first). */
        uint32_t x = (crc >> 8) ^ data[i];
        x ^= x >> 4;
        crc = (uint16_t)((crc << 8) ^ (x << 12) ^ (x << 5) ^ x);
    }
    return crc;
}

uint16_t fgbl_crc16(const uint8_t *data, size_t size)
{
    return fgbl_crc16_update(UINT16_C(0xffff), data, size);
}

static void append_request(FgblService *service, const uint8_t *data,
                           uint8_t length)
{
    uint16_t remaining = service->expected_length - service->request_length;
    if (length > remaining) {
        length = (uint8_t)remaining;
    }
    for (uint8_t i = 0; i < length; i++) {
        service->request[service->request_length++] = data[i];
    }
}

static int send_flow_control(FgblService *service)
{
    const uint8_t frame[3] = {0x30, ISOTP_RX_BLOCK_SIZE, 0};
    return service->io.send(service->io.context, frame, sizeof(frame));
}

static int receive_packet_frame(FgblService *service, const uint8_t *frame,
                                uint8_t length)
{
    if (length == 0 || length > 8) {
        return -1;
    }
    uint8_t type = frame[0] & 0xf0u;
    if (type == 0x00u) {
        uint8_t size = frame[0] & 0x0fu;
        service->receiving = false;
        if (size == 0 || size > length - 1u) {
            return -1;
        }
        service->request_length = 0;
        service->expected_length = size;
        append_request(service, frame + 1, (uint8_t)(length - 1u));
        return 1;
    }
    if (type == 0x10u) {
        if (length < 2) {
            service->receiving = false;
            return -1;
        }
        uint16_t size = (uint16_t)(((uint16_t)(frame[0] & 0x0fu) << 8) | frame[1]);
        service->receiving = false;
        if (size <= 7 || size > FGBL_SERVICE_PACKET_MAX) {
            return -1;
        }
        service->request_length = 0;
        service->expected_length = size;
        service->next_sequence = 1;
        service->block_count = 0;
        service->receiving = true;
        append_request(service, frame + 2, (uint8_t)(length - 2u));
        if (send_flow_control(service) != 0) {
            service->receiving = false;
            return -1;
        }
        return 0;
    }
    if (type != 0x20u || !service->receiving || length < 2 ||
        (frame[0] & 0x0fu) != service->next_sequence) {
        service->receiving = false;
        return -1;
    }
    service->next_sequence = (uint8_t)((service->next_sequence + 1u) & 0x0fu);
    append_request(service, frame + 1, (uint8_t)(length - 1u));
    if (service->request_length == service->expected_length) {
        service->receiving = false;
        return 1;
    }
    if (++service->block_count == ISOTP_RX_BLOCK_SIZE) {
        service->block_count = 0;
        if (send_flow_control(service) != 0) {
            service->receiving = false;
            return -1;
        }
    }
    return 0;
}

static int wait_flow_control(FgblService *service, uint8_t *block_size)
{
    uint32_t started = service->io.millis(service->io.context);
    while ((uint32_t)(service->io.millis(service->io.context) - started) < 1000u) {
        uint8_t frame[8];
        uint8_t length = 0;
        service->io.housekeeping(service->io.context);
        int result = service->io.receive(service->io.context, frame, &length);
        if (result <= 0 || length == 0 || length > 8) {
            continue;
        }
        uint8_t type = frame[0] & 0xf0u;
        if (type == 0x00u || type == 0x10u) {
            for (uint8_t i = 0; i < length; i++) {
                service->pending_frame[i] = frame[i];
            }
            service->pending_length = length;
            service->pending = true;
            return -1;
        }
        if (type != 0x30u || length < 3) {
            continue;
        }
        if ((frame[0] & 0x0fu) == 1) {
            continue;
        }
        if ((frame[0] & 0x0fu) != 0 || frame[2] != 0) {
            return -1;
        }
        *block_size = frame[1];
        return 0;
    }
    return -1;
}

static int send_can_packet(void *context, const uint8_t *packet, uint16_t packet_length)
{
    FgblService *service = context;
    uint8_t frames[8 * FGBL_SERVICE_TX_FRAMES];
    _Static_assert(sizeof(frames) <= UINT8_MAX, "CAN batch must fit the send length");
    frames[0] = (uint8_t)(0x10u | (packet_length >> 8));
    frames[1] = (uint8_t)packet_length;
    for (uint8_t i = 0; i < 6; i++) {
        frames[i + 2] = packet[i];
    }
    if (service->io.send(service->io.context, frames, 8) != 0) {
        return -1;
    }
    uint8_t block_size;
    if (wait_flow_control(service, &block_size) != 0) {
        return -1;
    }
    uint16_t offset = 6;
    uint8_t sequence_number = 1;
    uint8_t block_count = 0;
    uint8_t used = 0;
    while (offset < packet_length) {
        uint16_t remaining = packet_length - offset;
        uint8_t chunk = (uint8_t)(remaining > 7 ? 7 : remaining);
        frames[used++] = (uint8_t)(0x20u | sequence_number);
        for (uint8_t i = 0; i < chunk; i++) {
            frames[used++] = packet[offset++];
        }
        sequence_number = (uint8_t)((sequence_number + 1u) & 0x0fu);
        bool block_end = block_size != 0 && ++block_count == block_size;
        if (used == sizeof(frames) || block_end || offset == packet_length) {
            if (service->io.send(service->io.context, frames, used) != 0) return -1;
            used = 0;
        }
        if (block_end && offset < packet_length) {
            block_count = 0;
            if (wait_flow_control(service, &block_size) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

int fgbl_service_packet(FgblService *service, const uint8_t *request, uint16_t size,
                        FgblTransmit transmit, void *context)
{
    if (service->active || service->receiving || service->pending || !transmit) return -1;
    if (size < 10 || size > FGBL_SERVICE_PACKET_MAX || request[0] != 0xa5) return 0;
    service->active = true;
    uint8_t command = request[2];
    uint16_t sequence = get_u16(request + 4);
    uint16_t length = get_u16(request + 6);
    uint8_t status = FGBL_SERVICE_OK;
    FgblServiceReply reply = {FGBL_SERVICE_BAD_COMMAND, 0, false};
    if ((uint32_t)size != 10u + length) {
        status = FGBL_SERVICE_BAD_LENGTH;
    } else if (request[1] != 2) {
        status = FGBL_SERVICE_BAD_VERSION;
    } else if (get_u16(request + 8 + length) !=
               fgbl_crc16(request, (size_t)(8u + length))) {
        status = FGBL_SERVICE_BAD_CRC;
    } else if (request[3] != 0) {
        status = FGBL_SERVICE_BAD_LENGTH;
    } else if (service->handler != 0) {
        reply = service->handler(service->handler_context, command, request + 8,
                                 length, service->response + 8);
        status = reply.status;
        if (reply.length > FGBL_SERVICE_PAYLOAD_MAX || status != FGBL_SERVICE_OK) {
            reply.length = 0;
            reply.deferred = false;
            if (status == FGBL_SERVICE_OK) {
                status = FGBL_SERVICE_BAD_LENGTH;
            }
        }
    } else {
        status = FGBL_SERVICE_BAD_COMMAND;
    }
    uint8_t *response = service->response;
    uint16_t body = (uint16_t)(8u + reply.length);
    response[0] = 0xa5;
    response[1] = 2;
    response[2] = command;
    response[3] = status;
    put_u16(response + 4, sequence);
    put_u16(response + 6, reply.length);
    put_u16(response + body, fgbl_crc16(response, body));
    int result = transmit(context, response, (uint16_t)(body + 2u));
    if (result == 0 && reply.deferred && service->io.after_send != 0) {
        service->io.after_send(service->io.context, command);
    }
    service->active = false;
    return result;
}

void fgbl_service_init(FgblService *service, FgblServiceIo io,
                       FgblServiceHandler handler, void *handler_context)
{
    service->request_length = 0;
    service->expected_length = 0;
    service->next_sequence = 0;
    service->block_count = 0;
    service->receiving = false;
    service->last_frame_ms = 0;
    service->pending = false;
    service->pending_length = 0;
    service->active = false;
    service->io = io;
    service->handler = handler;
    service->handler_context = handler_context;
}

int fgbl_service_poll(FgblService *service)
{
    if (service->active) return -1;
    uint8_t frame[8];
    uint8_t length = 0;
    int result;
    service->io.housekeeping(service->io.context);
    if (service->receiving && service->io.millis(service->io.context) - service->last_frame_ms >= 1000u) {
        service->receiving = false;
    }
    if (service->pending) {
        length = service->pending_length;
        for (uint8_t i = 0; i < length; i++) {
            frame[i] = service->pending_frame[i];
        }
        service->pending = false;
        result = 1;
    } else {
        result = service->io.receive(service->io.context, frame, &length);
    }
    if (result <= 0) {
        if (result < 0) service->receiving = false;
        return result;
    }
    if (!length || length > 8) {
        service->receiving = false;
        return -1;
    }
    result = receive_packet_frame(service, frame, length);
    if (service->receiving) service->last_frame_ms = service->io.millis(service->io.context);
    if (result > 0) {
        return fgbl_service_packet(service, service->request, service->request_length,
                                   send_can_packet, service);
    }
    return result;
}
