# fgbl-service-core

A freestanding C11 bootloader service for Air11 on STM32H753. Airbreak and
OpenFGBL use the same [protocol](docs/protocol.md), ISO-TP transport,
FDCAN1 driver, block codec and storage checks.

## Integration

Compile the C files in `src/` for the bootloader ABI. Add `include/` and
`third_party/lz4/` to the header search path. Compile `third_party/lz4/lz4.c`
once. Freestanding builds define `LZ4_FREESTANDING=1` and map
`LZ4_memcpy`, `LZ4_memmove` and `LZ4_memset` to their memory primitives.

1. Initialize a [storage context](include/fgbl/storage.h) with the internal
   flash and SPI NOR drivers. Use [the memory driver](include/fgbl/memory.h)
   for the three RAM and register targets. Callbacks return a positive
   value on success. The core verifies each operation by reading it back.
   Keep the storage context across transport restarts.
2. Provide [command state](include/fgbl/commands.h) with a 16-byte identity,
   a raw block buffer of `FGBL_SERVICE_BLOCK_MAX` bytes and aligned
   `LZ4_stream_t` storage. Capture the running image's policy and ordered
   digest list before any image replacement. Read live flash flags on
   each SECURITY_INFO request.
3. Select the kernel clock, reset the controller and call
   [fgbl_fdcan_init](include/fgbl/fdcan.h). The bootloader supplies
   monotonic milliseconds and a bounded housekeeping callback for polling
   and wait loops. The storage readiness callback runs at idle boundaries
   before flash or NOR operations.
4. Initialize one [session](include/fgbl/service.h) with `fgbl_service_init`
   and `fgbl_service_dispatch`. Call `fgbl_service_poll` for CAN frames.
   A transport with complete packets can call `fgbl_service_packet` with
   a synchronous transmitter. Return zero only after final TX confirmation.
   The service then invokes `after_send` for deferred actions.

Run the service on one event loop. Serialize callers and keep all buffers
alive through transmission. Reserve RAM for the service, drivers, lookup
data, stack and interrupts when the running flash image may be unavailable.
The bootloader owns the watchdog and timeouts inside blocking hardware calls.

## Licensing

The service is distributed under the [MIT license](LICENSE).
[LZ4 1.10.0](https://github.com/lz4/lz4/tree/v1.10.0/lib) by Yann Collet
uses the [BSD 2-Clause license](third_party/lz4/LICENSE). This copy rejects
zero match distances on all three safe decoder paths. Include both notices
and licenses when distributing binaries.

[Project repository](https://github.com/m-kozlowski/fgbl-service-core)
