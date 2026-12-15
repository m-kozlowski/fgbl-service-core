# Air11 Bootloader Service Protocol

A host uses the Air11 bootloader service to read, erase and write storage
over CAN, query the running bootloader and request a reset. Each request
and response occupies one ISO-TP (ISO 15765-2) packet.

MUST, SHOULD and MAY indicate host requirements, recommendations and
options, respectively.

## Contents

- [Transport](#transport)
- [ISO-TP framing](#iso-tp-framing)
- [Service packet](#service-packet)
- [Versioning and compatibility](#versioning-and-compatibility)
- [Transactions](#transactions)
- [Command space](#command-space)
- [Targets and geometry](#targets-and-geometry)
- [Commands](#commands)
  - [INFO](#info-0x02)
  - [READ](#read-0x03)
  - [ERASE](#erase-0x04)
  - [WRITE](#write-0x05)
  - [RESET](#reset-0x06)
  - [READ_LZ4](#read_lz4-0x07)
  - [WRITE_LZ4](#write_lz4-0x08)
  - [SECURITY_INFO](#security_info-0x09)
  - [DIAGNOSTICS](#diagnostics-0x0a)
- [Status values](#status-values)
- [Error mapping](#error-mapping)

## Transport

The service uses classic CAN.

| Setting | Value |
|---------|-------|
| Bitrate | 1 Mbit/s |
| Identifier format | standard 11-bit |
| Frame type | data frame |
| Maximum CAN payload | 8 bytes |
| Host to service | `0x3c1` |
| Service to host | `0x3c0` |

## ISO-TP framing

The host MUST use normal-addressing ISO-TP. The first CAN data byte
contains the protocol control information (PCI). The 12-bit First Frame
length limits each packet to 4095 bytes.

| Frame | PCI layout | Data |
|-------|------------|------|
| Single Frame | `0x0L` | `L` packet bytes, where `1 <= L <= 7` |
| First Frame | `0x1H LL` | First 6 packet bytes. Length is 256 times H plus LL |
| Consecutive Frame | `0x2S` | Up to 7 packet bytes. Sequence `S` wraps modulo 16 |
| Flow Control | `0x3F BS ST` | flow status, block size, separation time |

The header and CRC alone occupy 10 bytes. Every service packet requires
a First Frame and at least one Consecutive Frame. A Single Frame holds
at most seven bytes, so the service discards it without replying.

Flow Control status `F` is `0` for Continue To Send, `1` for Wait and `2`
for Overflow. `BS` counts Consecutive Frames. `ST` encodes the minimum
separation time (`STmin`) in milliseconds for `0x00..0x7f` and in steps of
100 microseconds for `0xf1..0xf9` (100 to 900 microseconds).

When sending a request, the host MUST honor each Flow Control frame.
It MUST wait for Continue To Send after the First Frame and, for nonzero
`BS`, after each block before sending more frames. Each Continue To Send
sets the block size and minimum separation time for the next block.

When receiving a response, the host MUST advertise `STmin=0`. The service
honors the host's block size. With a zero block size, the service sends
the rest of the packet without further Flow Control. The service accepts
Continue To Send and Wait. Overflow, an unknown flow status or a nonzero
separation time on Continue To Send ends the transfer.

The service discards an unfinished request 1000 ms after the last accepted
frame. It waits up to 1000 ms for each response Flow Control frame.
Wait frames leave this deadline unchanged. A First Frame or Single Frame
interrupts a partially received request or a response waiting for Flow
Control. Only a First Frame starts a new request.

## Service packet

The host MUST encode and decode multibyte integers in the service packet
in little-endian order. The types `u8`, `u16` and `u32` denote unsigned
integers of 8, 16 and 32 bits. `bytes[N]` denotes a fixed-length field of
N bytes.

| Offset | Type | Field | Request value |
|--------|------|-------|---------------|
| `0x00` | `u8` | magic | MUST be `0xa5` |
| `0x01` | `u8` | protocol version | MUST be `2` |
| `0x02` | `u8` | command | command ID |
| `0x03` | `u8` | status | MUST be `0` |
| `0x04` | `u16` | sequence | host-selected transaction value |
| `0x06` | `u16` | payload length | number of payload bytes |
| `0x08` | `bytes` | payload | command-specific |
| after payload | `u16` | CRC16 | computed CRC16-CCITT-FALSE value |

The host MUST compute CRC16-CCITT-FALSE over the eight-byte header and
payload using polynomial `0x1021`, initial value `0xffff` and no final XOR.
The host MUST limit the payload to 4085 bytes.

An INFO request with sequence `0x1234` has the following encoding.

```text
a5 02 02 00 34 12 00 00 d1 df
```

## Versioning and compatibility

The packet header and INFO reply identify the service.

| Identifier | Location | Meaning |
|------------|----------|---------|
| protocol version | packet header byte 1 | compatibility of framing and existing command semantics |
| service version | first three INFO payload bytes | exact service implementation release |
| bootloader build ID | remaining INFO payload bytes | running bootloader build |

The host MUST reject responses with an unsupported protocol version.
Bootloaders with the same service version provide the same set of
shared commands, common reply formats and storage targets. The host
SHOULD use the build ID to select
[bootloader-specific commands](#command-space).

A change to existing framing, command, target or status semantics requires
a new protocol version and a new major service version. Compatible
additions increment the minor component of the service version. Fixes
increment its patch component.

## Transactions

The host MUST send only one request at a time. The service sends one
response per accepted request.

To identify late replies, the host SHOULD increment the 16-bit sequence
for each request, wrapping from `0xffff` to `0x0000`. The service echoes
the command and sequence. The host MUST check both along with the packet
length, magic, version and CRC before using a reply.

A successful response carries status `0x00`. An error response carries a
nonzero status and an empty payload.

The service sends only the final result. For ERASE, WRITE and WRITE_LZ4,
the host SHOULD include read-back verification in the operation timeout.
For example, the host MAY set a 10 s timeout for ERASE of one 128 KiB
`FGCB` sector. Resending a request starts a new operation even with the
same sequence.

After a timeout, the host MUST treat the result as unknown. It MAY retry
queries and reads. Before repeating an erase or write, the host SHOULD
reconnect and inspect the affected range where possible.

## Command space

The one-byte command field selects an operation. Shared commands and
bootloader-specific extensions use a single set of IDs. Each new command
takes an unassigned ID. Each ID has the same meaning across all
bootloaders using this protocol version.

| Range | Assignment |
|-------|------------|
| `0x00` | reserved |
| `0x01` | reserved for AirCANnect |
| `0x02` | INFO |
| `0x03` | READ |
| `0x04` | ERASE |
| `0x05` | WRITE |
| `0x06` | RESET |
| `0x07` | READ_LZ4 |
| `0x08` | WRITE_LZ4 |
| `0x09` | SECURITY_INFO |
| `0x0a` | DIAGNOSTICS |
| `0x0b..0x0c` | unassigned |
| `0x0d` | ENABLE_SECURITY (OpenFGBL extension) |
| `0x0e` | DISABLE_SECURITY (OpenFGBL extension) |
| `0x0f..0xff` | unassigned |

The host MUST use only commands assigned to the running bootloader.
The service returns `BadCommand` for any other command.

## Targets and geometry

The host selects a storage target by its one-byte ID. It MUST check the
range and alignment before issuing a request.

| Target | Value | Address model |
|--------|-------|---------------|
| reserved | `0x00` | none |
| `FGCB` | `0x01` | absolute internal flash address |
| `SPIN` | `0x02` | offset from start of SPI NOR |
| `BKPS` | `0x03` | offset from start of backup SRAM |
| `SRAM` | `0x04` | absolute AXI SRAM address |
| `RTCB` | `0x05` | byte offset from `BKP0R` |
| reserved | `0x06..0xff` | none |

| Property | `FGCB` | `SPIN` | `BKPS` | `SRAM` | `RTCB` |
|----------|--------|--------|--------|--------|--------|
| Start | `0x08000000` | `0x00000000` | `0x00000000` | `0x24000000` | `0x00000000` |
| Size | `0x00200000` | `0x01000000` | `0x00001000` | `0x00080000` | `0x00000080` |
| Erase unit | `0x20000` | `0x1000` or `0x10000` | none | none | none |
| Program unit | 32 bytes | byte ranges, split at 256-byte pages | byte ranges | byte ranges | 4 bytes |

`RTCB` addresses 32 RTC backup registers, `BKP0R..BKP31R`, at physical
addresses `0x58004050..0x580040CC`. The host MUST align both offset and length
to four bytes.

Firmware images use these internal flash regions. The host addresses
all of them through the `FGCB` target.

| Region | Start | Length |
|--------|-------|--------|
| `FGBL` | `0x08000000` | `0x00020000` |
| `CONF` | `0x08020000` | `0x00020000` |
| `APPL` | `0x08040000` | `0x001c0000` |
| `FGCB` (complete image) | `0x08000000` | `0x00200000` |

## Commands

### INFO (`0x02`)

The host MUST send an empty payload. The service returns its version and
the bootloader build ID in a 19-byte payload.

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | service major version |
| `0x01` | `u8` | service minor version |
| `0x02` | `u8` | service patch version |
| `0x03` | `bytes[16]` | bootloader build ID in ASCII |

The host MUST read the build ID up to the first NUL or the end of the
field.

### READ (`0x03`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u16` | requested data length |

The host MUST request 1 to 4085 bytes. The response payload contains
exactly the requested data. `RTCB` returns each register as a little-endian
32-bit value.

### ERASE (`0x04`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u32` | erase length |

For `FGCB`, the host MUST select one aligned 128 KiB sector. For `SPIN`,
it MUST select one aligned 4 KiB or 64 KiB block. The service returns
`BadTarget` for `BKPS`, `SRAM` and `RTCB`.

The service reads the selected range back and verifies that every byte
is `0xff` before reporting success. The successful reply has an empty
payload.

### WRITE (`0x05`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `bytes` | data to program |

The host MUST send 1 to 4080 data bytes. For `FGCB`, the host MUST align
both address and length to 32 bytes. This limits a single `FGCB` write
to 4064 data bytes.

The host MUST erase the destination before programming `FGCB` or `SPIN`.
The service splits internal flash writes at sector boundaries and NOR
writes at page boundaries. It writes `BKPS`, `SRAM` and `RTCB` directly.
`BKPS` and `SRAM` accept unaligned byte ranges. `RTCB` accepts whole
32-bit registers.

The service reads back each fragment and compares it with the request.
The successful response payload is empty.

The service marks an internal flash sector if an erase, write or
verification fails. While any sector is marked, the service refuses
WRITE and WRITE_LZ4 to every `FGCB` sector with `WriteFailure`. A
successful ERASE clears the mark on the erased sector. Marks survive
a transport restart. If the service refuses an operation before it
starts, the marks remain unchanged.

If a write spans multiple fragments, earlier fragments can remain written
after a later failure. The service can refuse a write when the supply is
unstable or the destination overlaps memory the bootloader is using.

### RESET (`0x06`)

The host MUST send an empty payload. The service replies with an empty
payload and requests a system reset only after the CAN controller confirms
transmission of the success reply.

### READ_LZ4 (`0x07`)

The request uses the READ layout. The host MUST request 1 to 4080 bytes
of uncompressed data.

Response payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | codec (`0` raw, `1` LZ4 block) |
| `0x01` | `u16` | raw length |
| `0x03` | `bytes` | encoded data |

The host MUST check that the raw length matches the requested length.
Codec `0` carries exactly that many raw bytes. Codec `1` carries an
independent LZ4 block without a size prefix, frame header, checksum or
dictionary. The host MUST reject a block that does not decode to the
declared raw length. The service uses codec `1` only when compression
reduces the block size.

### WRITE_LZ4 (`0x08`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u16` | raw length |
| `0x07` | `bytes` | LZ4 block |

The host MUST declare a raw length of 1 to 4080 bytes. It MUST supply an
LZ4 block of 1 to 4078 bytes that decodes to exactly that length. The
decoded range follows the target, alignment, erase, programming and
read-back rules of WRITE. The successful response payload is empty.

### SECURITY_INFO (`0x09`)

The host MUST send a single `0x01` byte for the common reply. It MAY
send an empty payload for a bootloader-specific reply. In every layout,
the first two bytes report live hardware state. The remaining fields
describe the running bootloader even during replacement of its flash
image.

Flags use `0` for no, `1` for yes and `0xff` for unknown. OTA flags can
also be `2` when the bootloader does not support the corresponding OTA
format. Each key digest is the SHA-256 hash of the 512-byte modulus
followed by the 3-byte exponent, both big-endian. The primary key comes
first.

**Common reply (7, 39 or 71 bytes)**

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | MCU SECURITY enabled |
| `0x01` | `u8` | MCU SECURITY enabled and bank 1 has a nonempty secure area |
| `0x02` | `u8` | FGBL signature required at startup |
| `0x03` | `u8` | CONF and APPL signatures required at startup |
| `0x04` | `u8` | OTA 0006 container signature required |
| `0x05` | `u8` | OTA 0005 allows FGBL and FGCB |
| `0x06` | `u8` | OTA 0006 allows FGBL and FGCB |
| `0x07` | `bytes[32]` | primary key digest in 39- and 71-byte payloads |
| `0x27` | `bytes[32]` | second key digest in 71-byte payloads |

**Bootloader-specific replies**

When the request payload is empty, the host MUST select the layout by
the length of the successful response payload.

**Airbreak (4 or 36 bytes)**

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `bytes[2]` | hardware flags as in the common reply |
| `0x02` | `u8` | combined startup signature requirement for FGBL, CONF and APPL |
| `0x03` | `u8` | OTA 0006 container signature required |
| `0x04` | `bytes[32]` | primary key digest in 36-byte payloads |

Airbreak reports `0xff` at offset `0x02` when the two startup signature
flags in the common reply differ.

**OpenFGBL (3, 35 or 67 bytes)**

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `bytes[2]` | hardware flags as in the common reply |
| `0x02` | `u8` | policy bitmask |
| `0x03` | `bytes[32]` | primary key digest in 35- and 67-byte payloads |
| `0x23` | `bytes[32]` | second key digest in 67-byte payloads |

| Policy bit | Meaning when set |
|------------|------------------|
| 0 | OTA 0006 requires a container signature |
| 1 | Startup requires signatures for CONF and APPL |
| 2 | OTA 0005 rejects FGBL and FGCB |
| 3 | OTA 0006 rejects FGBL and FGCB |
| 4..7 | reserved |

The host MUST reject replies with invalid flags, invalid payload lengths
or any reserved policy bit set. For common and OpenFGBL replies, it MUST
also reject duplicate digests and a signature requirement without a key.

### DIAGNOSTICS (`0x0a`)

The host MUST send one byte to retrieve the service entry details or run
read-only checks on the device.

| Selector | Operation | Reply size |
|----------|-----------|------------|
| `0` | Read the entry summary without probing storage | 24 bytes |
| `1` | Start a scan, replacing any unfinished scan | 64 bytes |
| `2` | Continue the current scan | 64 bytes |

The host MUST check the reply size and format. For a 64-byte reply it
MUST also check the remaining work at offset `0x3c` and reject unknown
values.

| Value | Remaining work | Host action |
|-------|----------------|-------------|
| `0` | None | Use the completed report. |
| `1` | Basic checks | The host MUST send selector `2` to obtain the basic results. |
| `2` | Staged OTA payload only | The host MAY stop with the basic results or send selector `2` to continue verification. |

When only the payload check remains, all other checks are complete.
The host can already report the container format and target. Container
integrity stays at `0` (not checked) until verification finishes. Both
NOR reread counts for the scan can still increase.

Any intervening command cancels the scan. After a timeout, the host
SHOULD restart with selector `1`.

**Entry summary**

The first 24 bytes describe the current service entry, even after a
transport restart or changes to storage. The failure and the operation
that triggered a retry can refer to different sectors.

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | report format, `2` |
| `0x01` | `u8` | entry reason, `5` for manual entry |
| `0x02` | `u8` | OTA target at entry |
| `0x03` | `u8` | retry result (`0` none, `1` successful, `2` failed, `3` interrupted) |
| `0x04` | `bytes[8]` | failure that caused service entry |
| `0x0c` | `bytes[8]` | failure that triggered a retry |
| `0x14` | `u16` | NOR rereads after CRC errors during boot |
| `0x16` | `u16` | successful rereads during boot |

**Failure record**

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | operation |
| `0x01` | `u8` | error |
| `0x02` | `u8` | affected region |
| `0x03` | `u8` | reserved |
| `0x04` | `u32` | flash address of the affected operation |

The bootloader defines the automatic entry reasons, operations and errors.
In either failure record, zero means no detail for that field. Region
and OTA target codes are `0` unknown, `1` FGBL, `2` CONF, `3` APPL,
`4` APCX and `5` FGCB. APCX combines CONF and APPL.

**Scan results**

A successful command can report individual check failures. The host
MUST distinguish checks that passed from checks the bootloader skipped
or could not perform.

| Offset | Type | Field |
|--------|------|-------|
| `0x18` | `u32` | reset flags (RCC RSR) |
| `0x1c` | `u32` | boot counter |
| `0x20` | `u16` | [marked flash sectors](#write-0x05), bit 0 for the first 128 KiB sector |
| `0x22` | `u16` | supply ADC sample (2199 corresponds to 22 V) |
| `0x24` | `u8` | CPU clock (`1` HSI 64 MHz, `2` PLL1P 200 MHz) |
| `0x25` | `u8` | FDCAN clock (`1` HSE, `2` PLL1Q from HSE, `3` PLL1Q from HSI, `4` PLL2Q from HSI) |
| `0x26` | `u8` | FDCAN initialization failures, saturated at 255 |
| `0x27` | `u8` | first FDCAN timeout (`0` none, `1` leave clock stop, `2` enter INIT, `3` enable configuration, `4` leave INIT, `5` transmit) |
| `0x28` | `u8` | clock and supply readiness for writes |
| `0x29` | `u8` | OTA pending (`1` no, `2` yes) |
| `0x2a` | `bytes[3]` | CRC16 results for FGBL, CONF and APPL |
| `0x2d` | `bytes[3]` | RSA results for FGBL, CONF and APPL |
| `0x30` | `bytes[3]` | SPI NOR JEDEC ID in device order |
| `0x33` | `u8` | upgrade volume check |
| `0x34` | `u8` | upgrade file check |
| `0x35` | `u8` | staged container format (`5` or `6`) |
| `0x36` | `u8` | staged target |
| `0x37` | `u8` | container integrity check |
| `0x38` | `u16` | NOR rereads after CRC errors during this scan |
| `0x3a` | `u16` | successful rereads during this scan |
| `0x3c` | `u8` | remaining work |
| `0x3d` | `bytes[3]` | reserved |

All bits set indicate unavailable reset flags, boot counter or ADC
sample. Zero means unknown for the CPU and FDCAN clocks, write readiness,
OTA pending state, JEDEC ID and container format. NOR counts saturate at
65535.

Write readiness codes are `1` ready, `2` flash timing unconfirmed,
`3` voltage scaling unconfirmed, `4` low supply, `5` ADC unavailable and
`6` waiting for stable supply. The host SHOULD check the sector mask
separately before writing internal flash.

Check results are `0` not checked, `1` OK, `2` invalid, `3` read error,
`4` not required, `5` not applicable and `6` malformed. For the upgrade
file, `1` means present and `2` means missing. The file can be present
without a pending OTA request.

## Status values

The host MUST treat every nonzero status as failure, including unknown
values. Bootloader-specific statuses start at `0x0e`.

| Value | Name | Meaning |
|-------|------|---------|
| `0x00` | `OK` | command completed |
| `0x01` | `BadCommand` | command is not assigned to this bootloader |
| `0x02` | `BadLength` | packet or command payload is invalid |
| `0x03` | `BadCrc` | packet CRC does not match |
| `0x04` | `BadVersion` | protocol version is unsupported |
| `0x05` | `BadTarget` | target is unknown or does not support this operation |
| `0x06` | `RangeError` | range outside the target or invalid `FGCB` or `RTCB` length or alignment |
| `0x07` | `ReadFailure` | bootloader denies `FGCB` read access or storage read fails |
| `0x08` | `EraseFailure` | invalid `SPIN` block size or alignment, erase refusal, erase failure or verification failure |
| `0x09` | `WriteFailure` | write is refused, programming fails or read-back fails |
| `0x0a` | `VerifyFailure` | write verification mismatch, invalid SECURITY_INFO data or invalid scan continuation |
| `0x0b` | - | reserved for AirCANnect |
| `0x0c` | `DecodeFailure` | compressed data is invalid or has the wrong raw length |
| `0x0d` | - | reserved for AirCANnect |

## Error mapping

The service reports the first error in validation order. Malformed ISO-TP
traffic and packets shorter than the header and CRC produce no reply.

### General packet validation

| Condition | Status |
|-----------|--------|
| magic is not `0xa5` | no response |
| complete packet size differs from `8 + payload_length + 2` | `BadLength` |
| protocol version is unsupported | `BadVersion` |
| CRC16 does not match | `BadCrc` |
| request status is not zero | `BadLength` |
| command is not assigned to this bootloader | `BadCommand` |

### Command validation

For READ and READ_LZ4, only `FGCB` has an access check. A denial takes
precedence over a range error on that target.

| Command | Condition | Status |
|---------|-----------|--------|
| INFO | payload is not empty | `BadLength` |
| READ | payload size is not 7 bytes | `BadLength` |
| READ | length is zero or greater than 4085 | `BadLength` |
| READ | target is unknown | `BadTarget` |
| READ | target is `FGCB` and the bootloader denies read access | `ReadFailure` |
| READ | requested range is outside the target | `RangeError` |
| READ | `RTCB` offset or length is not 4-byte aligned | `RangeError` |
| READ | storage read fails | `ReadFailure` |
| ERASE | payload size is not 9 bytes | `BadLength` |
| ERASE | target is unknown | `BadTarget` |
| ERASE | target is `BKPS`, `SRAM` or `RTCB` | `BadTarget` |
| ERASE | requested range is outside the target | `RangeError` |
| ERASE | `FGCB` length is not 128 KiB or address is not sector-aligned | `RangeError` |
| ERASE | `SPIN` length is neither 4 nor 64 KiB or offset is not a multiple of the length | `EraseFailure` |
| ERASE | service refuses the erase | `EraseFailure` |
| ERASE | erase or erased-state verification fails | `EraseFailure` |
| WRITE | payload contains no data or data exceeds 4080 bytes | `BadLength` |
| WRITE | target is unknown | `BadTarget` |
| WRITE | requested range is outside the target | `RangeError` |
| WRITE | `RTCB` offset or data length is not 4-byte aligned | `RangeError` |
| WRITE | `FGCB` address or data length is not 32-byte aligned | `RangeError` |
| WRITE | target is `FGCB` and any sector is marked | `WriteFailure` |
| WRITE | service refuses the write | `WriteFailure` |
| WRITE | programming or read-back fails | `WriteFailure` |
| WRITE | read-back data differs from request data | `VerifyFailure` |
| RESET | payload is not empty | `BadLength` |
| READ_LZ4 | payload size is not 7 bytes | `BadLength` |
| READ_LZ4 | raw length is zero or greater than 4080 | `BadLength` |
| READ_LZ4 | invalid target, denied access or invalid range | same status as READ |
| READ_LZ4 | storage read fails | `ReadFailure` |
| WRITE_LZ4 | metadata, raw length or encoded length is invalid | `BadLength` |
| WRITE_LZ4 | target, range or alignment is invalid | same status as WRITE |
| WRITE_LZ4 | block does not decode to the declared raw length | `DecodeFailure` |
| WRITE_LZ4 | target is `FGCB` and any sector is marked | `WriteFailure` |
| WRITE_LZ4 | service refuses the write | `WriteFailure` |
| WRITE_LZ4 | programming or read-back fails | `WriteFailure` |
| WRITE_LZ4 | read-back data differs from decoded data | `VerifyFailure` |
| SECURITY_INFO | payload is neither empty nor a single `0x01` byte | `BadLength` |
| SECURITY_INFO | bootloader cannot report security information | `BadCommand` |
| SECURITY_INFO | invalid key count or missing digest | `VerifyFailure` |
| DIAGNOSTICS | payload size is not 1 byte or selector exceeds 2 | `BadLength` |
| DIAGNOSTICS | bootloader cannot report diagnostics | `BadCommand` |
| DIAGNOSTICS | continuation requested without a pending scan | `VerifyFailure` |
