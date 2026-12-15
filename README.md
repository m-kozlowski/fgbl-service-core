# fgbl-service-core

A freestanding C11 bootloader service for Air11. It gives a host read and
write access to internal flash, SPI NOR, backup SRAM, AXI SRAM and RTC
backup registers over CAN.

The core provides the [service protocol](docs/protocol.md), ISO-TP
transport, CAN driver, LZ4 block compression and storage access with
read-back verification. The bootloader supplies the flash and NOR drivers.

## Integration

1. Initialize [FgblStorage](include/fgbl/storage.h) with the bootloader's
   flash and NOR drivers and the core's [memory driver](include/fgbl/memory.h).
2. Set up [FgblServiceCommands](include/fgbl/commands.h) with the storage
   context, bootloader build ID, LZ4 buffers and callbacks for security
   information and diagnostics.
3. Configure [FgblServiceIo](include/fgbl/service.h) with the CAN driver
   and the bootloader's `millis`, `housekeeping` and `after_send` callbacks.
4. Pass the I/O configuration to [fgbl_fdcan_init](include/fgbl/fdcan.h)
   to start the CAN controller.
5. Start the session with `fgbl_service_init`. Route commands through
   `fgbl_service_dispatch` and call `fgbl_service_poll` from the
   bootloader's event loop.

Serialize access to the session and keep its contexts and buffers alive
until it ends. During bootloader erase and programming, keep the service,
drivers, active interrupt handlers, vectors, stack and data in RAM.
The bootloader must service the watchdog and enforce timeouts inside
blocking driver calls.

## Licensing

The core uses the [MIT license](LICENSE). The modified copy of
[LZ4](https://github.com/lz4/lz4/tree/v1.10.0/lib) by Yann Collet uses the
[BSD 2-Clause license](third_party/lz4/LICENSE).
Include both copyright notices and licenses when distributing binaries.
