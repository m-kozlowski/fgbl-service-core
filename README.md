# fgbl-service-core

A freestanding C11 bootloader service for Air11. It gives a host read and
write access to internal flash, SPI NOR, backup SRAM, AXI SRAM and RTC
backup registers over CAN.

The core provides the [service protocol](docs/protocol.md), ISO-TP
transport, CAN driver, LZ4 block compression and storage access with
read-back verification. The bootloader supplies the flash and NOR drivers.

## Integration

1. Initialize [FgblStorage](include/fgbl/storage.h) with the flash and NOR
   driver callbacks. In the `read` and `write` callbacks, route RAM and
   register accesses to the [memory driver](include/fgbl/memory.h).
   Keep the same storage context across transport restarts to retain the
   failed-sector mask.
2. Set up [FgblServiceCommands](include/fgbl/commands.h) with the storage
   context, bootloader build ID, LZ4 buffers and `security_info` callback.
   Save the running bootloader's policy and key digests at service entry.
   Read live hardware flags in the callback for each `SECURITY_INFO` request.
3. Configure [FgblServiceIo](include/fgbl/service.h) with a millisecond
   clock and a bounded `housekeeping` callback. Use `fgbl_fdcan_receive`
   for `receive` and wrap `fgbl_fdcan_send` in the `send` callback.
   For `RESET`, the core calls `after_send` once the controller confirms
   the reply. Reset the device in that callback.
4. Select a 16 MHz CAN kernel clock, enable and reset the controller,
   then call [fgbl_fdcan_init](include/fgbl/fdcan.h). Check its result
   before starting the session.
5. Call `fgbl_service_init` with `fgbl_service_dispatch` and a pointer to
   the `FgblServiceCommands` instance. Run `fgbl_service_poll` in the
   bootloader's event loop. Transports that deliver complete packets
   can use `fgbl_service_packet`.

Serialize access to the session and keep its contexts and buffers alive
until it ends. During bootloader erase and programming, keep the service,
drivers, active interrupt handlers, vectors, stack and data in RAM.
The bootloader must service the watchdog and enforce timeouts inside
blocking driver calls.

## Licensing

[fgbl-service-core](https://github.com/m-kozlowski/fgbl-service-core)
uses the [MIT license](LICENSE). The modified copy of
[LZ4](https://github.com/lz4/lz4/tree/v1.10.0/lib) by Yann Collet uses the
[BSD 2-Clause license](third_party/lz4/LICENSE).
Include both copyright notices and licenses when distributing binaries.
