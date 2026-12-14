# Air11 Bootloader Service Protocol

Service 0.16.0 implements protocol version 2. Airbreak and OpenFGBL use
the same packet format for internal flash, SPI NOR, backup SRAM, AXI SRAM
and RTC backup registers. CAN uses ISO-TP to carry these packets.

## Contents

- [Transport](#transport)
- [Versioning and compatibility](#versioning-and-compatibility)
- [ISO-TP framing](#iso-tp-framing)
- [Service packet](#service-packet)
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
- [Status values](#status-values)
- [Error mapping](#error-mapping)
- [Implementation checklist](#implementation-checklist)

## Transport

Direct communication uses classic CAN.

| Setting | Value |
|---------|-------|
| Bitrate | 1 Mbit/s |
| Identifier format | standard 11-bit |
| Frame type | data frame |
| Maximum CAN payload | 8 bytes |
| Host to service | `0x3c1` |
| Service to host | `0x3c0` |

A client MUST NOT have more than one active transaction. The service MUST NOT
send unsolicited packets. A normal, unpatched application does not implement
this endpoint.

## Versioning and compatibility

Three independent identifiers are exposed.

| Identifier | Location | Meaning |
|------------|----------|---------|
| protocol version | packet header byte 1 | compatibility of framing and existing command semantics |
| service version | first three INFO payload bytes | exact service implementation release |
| bootloader build ID | remaining INFO payload bytes | native bootloader build containing the service |

Protocol version is the compatibility boundary. An incompatible change to the
packet envelope, transport rules, or meaning of an existing command, target,
or status MUST use a new protocol version. A compatible implementation MAY add
new command, target, or status values while retaining the existing values and
semantics.

A receiver that can parse the header but does not support its protocol version
MUST return `BadVersion`. A client MUST reject a response carrying a protocol
version it does not support.

Starting with 0.16.0, a published service version guarantees all eight
core commands, their reply formats, and the five storage targets. The
bootloader build ID identifies the running product and its extensions.
Airbreak implements the core commands. OpenFGBL also implements commands
`0x0d` and `0x0e` under its own boot contract.

A compatible addition increments the minor version. A compatible fix
increments the patch version. Incompatible wire changes require both a
new protocol version and a new major service version.

## ISO-TP framing

Complete service packets are transported using normal-addressing ISO-TP with
12-bit First Frame lengths. There is no address byte before the ISO-TP PCI.
The maximum complete packet is 4095 bytes.

| Frame | PCI layout | Data |
|-------|------------|------|
| Single Frame | `0x0L` | `L` packet bytes, where `1 <= L <= 7` |
| First Frame | `0x1H LL` | First 6 packet bytes. Length is 256 times H plus LL |
| Consecutive Frame | `0x2S` | Up to 7 packet bytes. Sequence `S` wraps modulo 16 |
| Flow Control | `0x3F BS ST` | flow status, block size, separation time |

The fixed service header and CRC occupy 10 bytes, so every valid service
packet uses a First Frame and at least one Consecutive Frame. Single Frame is
recognized by the transport decoder but cannot contain a complete service
packet.

The 0.16.0 service advertises `BS=32`, `STmin=0` while receiving requests. A
host MUST obey the values in each Flow Control frame rather than assume these
constants. It MUST stop after each nonzero `BS` block and wait for another
Continue To Send Flow Control frame.

When sending a response, the service MUST follow the `BS` supplied by the
host. `BS=0` permits sending the remainder of the packet without another Flow
Control frame. The 0.16.0 service transmitter supports only `STmin=0`. A
conforming host MUST advertise zero to that implementation. It accepts
Continue To Send and Wait flow statuses and rejects Overflow or unsupported
Flow Control values.

The receiver expires an unfinished request 1000 ms after the last accepted
frame. The sender abandons a response after 1000 ms waiting for Flow Control.
Wait frames do not extend this deadline. A new First Frame or Single Frame
during this wait immediately abandons the old response and is processed as
a new request.

The service sends Flow Control on `0x3c0` and the host on `0x3c1`.

## Service packet

All integer fields MUST be serialized little-endian.

| Offset | Size | Field | Request value |
|--------|------|-------|---------------|
| `0x00` | 1 | magic | MUST be `0xa5` |
| `0x01` | 1 | protocol version | MUST be `2` |
| `0x02` | 1 | command | command ID |
| `0x03` | 1 | status | MUST be `0` |
| `0x04` | 2 | sequence | host-selected transaction value |
| `0x06` | 2 | payload length | number of payload bytes |
| `0x08` | variable | payload | command-specific |
| after payload | 2 | CRC16 | header and payload |

The CRC MUST use CRC16-CCITT-FALSE with polynomial `0x1021`, initial value
`0xffff`, and no final XOR. It is stored little-endian and covers the
eight-byte header followed by the payload. It does not include the CRC field
itself.

The payload MUST NOT exceed 4085 bytes. The header and CRC add 10 bytes.

An INFO request with sequence `0x1234` has the following encoding.

```text
a5 02 02 00 34 12 00 00 d1 df
```

## Transactions

For every accepted request, the service MUST return one response with the same
command and sequence. A client MUST validate both fields before accepting the
response.

Successful responses MUST use status `0x00`. Error responses MUST preserve the
command and sequence and MUST carry no payload. The service does not retry
failed transactions.

Sequence distinguishes a response from a delayed response to an earlier
transaction. A client SHOULD increment the 16-bit value for each request and
MUST NOT accept a response with a different value. Wrap from `0xffff` to
`0x0000` is permitted.

The protocol defines no operation deadline and provides no progress or
keepalive packets. ERASE and WRITE respond only after storage verification.
After a timeout, a client MUST treat the result as unknown. It MAY retry INFO,
SECURITY_INFO or READ. Before repeating ERASE or WRITE, it SHOULD reconnect
and inspect the affected storage when doing so is possible. It MUST NOT
assume that absence of a response means that a mutation did not occur.

Malformed ISO-TP traffic, a packet shorter than the fixed header and CRC, or a
packet with the wrong magic MAY be discarded without a response.

## Command space

The command field is one byte.

| Range | Assignment |
|-------|------------|
| `0x00` | reserved |
| `0x01` | reserved by the device. AirCANnect-local ENTER |
| `0x02` | INFO |
| `0x03` | READ |
| `0x04` | ERASE |
| `0x05` | WRITE |
| `0x06` | RESET |
| `0x07` | READ_LZ4 |
| `0x08` | WRITE_LZ4 |
| `0x09` | SECURITY_INFO |
| `0x0a..0xff` | reserved for compatible extension |

Direct CAN clients MUST use only the assigned commands of their bootloader. The core
returns `BadCommand` for commands outside its table. Bootloader extensions
can handle their own commands before core dispatch.

## Targets and geometry

Protocol version 2 assigns these one-byte target IDs.

| Target | Value | Address model |
|--------|-------|---------------|
| reserved | `0x00` | none |
| `FGCB` | `0x01` | absolute STM32 address |
| `SPIN` | `0x02` | offset from start of SPI NOR |
| `BKPS` | `0x03` | offset from start of backup SRAM |
| `SRAM` | `0x04` | absolute AXI SRAM address |
| `RTCB` | `0x05` | byte offset from RTC_BKP0R |
| reserved | `0x06..0xff` | none |

The 0.16.0 implementation profile uses this geometry.

| Property | `FGCB` | `SPIN` | `BKPS` | `SRAM` | `RTCB` |
|----------|--------|--------|--------|--------|--------|
| Start | `0x08000000` | `0x00000000` | `0x00000000` | `0x24000000` | `0x00000000` |
| Size | `0x00200000` | `0x01000000` | `0x00001000` | `0x00080000` | `0x00000080` |
| Erase unit | `0x20000` | `0x1000` or `0x10000` | none | none | none |
| Program unit | 32 bytes | byte ranges, split at 256-byte pages | byte ranges | byte ranges | 4 bytes |

`RTCB` addresses 32 RTC backup registers, `BKP0R..BKP31R`, at physical
addresses `0x58004050..0x580040CC`. Its offset and length must be multiples
of four bytes.

Clients commonly group internal flash into four regions.

| Region | Start | Length |
|--------|-------|--------|
| `FGBL` | `0x08000000` | `0x00020000` |
| `CONF` | `0x08020000` | `0x00020000` |
| `APPL` | `0x08040000` | `0x001c0000` |
| `FGCB` | `0x08000000` | `0x00200000` |

These region names are client conveniences, not additional protocol target
IDs.

## Commands

### INFO (`0x02`)

The request payload MUST be empty.

The response payload MUST contain exactly 19 bytes.

| Offset | Size | Field |
|--------|------|-------|
| `0x00` | 1 | service major version |
| `0x01` | 1 | service minor version |
| `0x02` | 1 | service patch version |
| `0x03` | 16 | bootloader build ID in ASCII |

The build-ID field is fixed-width. Clients MUST stop at the first NUL if one
is present.

### READ (`0x03`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u16` | requested data length |

The requested length MUST be between 1 and 4085 bytes. The response payload
MUST contain exactly that many data bytes and no metadata.
`RTCB` returns each register as a little-endian 32-bit value.

### ERASE (`0x04`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u32` | erase length |

For `FGCB`, one request MUST select exactly one aligned 128 KiB sector. For
`SPIN`, one request MUST select one aligned 4 KiB or 64 KiB block. Before
returning success, the service MUST read the selected range back and verify
that every byte is `0xff`.

`BKPS`, `SRAM`, and `RTCB` do not support ERASE and return `BadTarget`.

The successful response payload MUST be empty.

### WRITE (`0x05`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | bytes | data to program |

WRITE data MUST NOT exceed 4080 bytes. `FGCB` addresses and lengths
MUST be multiples of 32, so its largest request contains 4064 data bytes.
`SPIN` writes MAY cross page boundaries. The service splits them into physical
page-program operations. `BKPS` and `SRAM` accept unaligned byte ranges and do
not require an erase operation. `RTCB` accepts whole 32-bit register values.

WRITE does not erase storage. Before programming `FGCB` or `SPIN`, the client
MUST issue suitable ERASE commands. `BKPS`, `SRAM`, and `RTCB` are overwritten directly.
Before returning success, the service MUST read each written fragment back and
compare it with the request.

The successful response payload MUST be empty.

For internal flash, a failed operation or failed readback marks the affected
sector. Subsequent internal flash writes fail until every marked sector has
been erased and verified. A transport restart within the running service
retains these marks. A refused operation before the hardware starts leaves
the mask unchanged. A failure during a multi-part request may follow a
successful write of the preceding part. A driver may refuse a write when
the supply is unstable or the destination overlaps the active workspace.

### RESET (`0x06`)

The request and successful response payloads MUST be empty. The service MUST
complete CAN transmission of the response before requesting an MCU system
reset.

### READ_LZ4 (`0x07`)

The request has the same layout as READ. The requested raw length MUST be
between 1 and 4080 bytes.

Response payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | codec: `0` raw, `1` LZ4 block |
| `0x01` | `u16` | raw length |
| `0x03` | bytes | encoded data |

The raw length MUST equal the requested length. Codec `0` data MUST contain
exactly that many bytes. Codec `1` data is an independent LZ4 block without a
size prefix, frame header, checksum, or dictionary. It MUST decode to exactly
the declared raw length. The service uses codec `1` only when the encoded data
is smaller than the raw block.

### WRITE_LZ4 (`0x08`)

Request payload

| Offset | Type | Field |
|--------|------|-------|
| `0x00` | `u8` | target |
| `0x01` | `u32` | offset or absolute address |
| `0x05` | `u16` | raw length |
| `0x07` | bytes | LZ4 block |

The raw length MUST be between 1 and 4080 bytes. The encoded block MUST contain
between 1 and 4078 bytes and MUST decode to exactly the declared raw length.
The decoded range follows the same target, alignment, erase, programming, and
readback rules as WRITE. The successful response payload MUST be empty.

### SECURITY_INFO (`0x09`)

Starting with service 0.16.0, send the single byte `0x01` for the common
reply. Its first two fields describe current hardware state. The remaining
fields describe the bootloader running in RAM, including when its image in
flash is being replaced.

| Offset | Bytes | Meaning |
| --- | ---: | --- |
| 0 | 1 | MCU SECURITY enabled |
| 1 | 1 | SECURITY enabled and bank 1 has a nonempty secure area |
| 2 | 1 | FGBL signature required at startup |
| 3 | 1 | CONF and APPL signatures required at startup |
| 4 | 1 | OTA 0006 container signature required |
| 5 | 1 | OTA 0005 allows FGBL and FGCB |
| 6 | 1 | OTA 0006 allows FGBL and FGCB |
| 7 | 0, 32 or 64 | SHA-256 digests of the configured public keys in build order |

Flags use `0` for no, `1` for yes and `0xff` for unknown. The three OTA
fields also accept `2` when the entire format is unsupported. Each key
digest covers the 512-byte modulus followed by the 3-byte exponent, both
big-endian. The primary key comes first. The client MUST reject invalid flags,
payload sizes other than 7, 39 or 71 bytes, duplicate digests and required
signatures without a key.

An empty request selects the product-specific response. Both
layouts begin with the two hardware flags above.

| Product | Remaining fields | Total bytes |
| --- | --- | --- |
| Airbreak | Combined boot signature requirement, OTA 0006 signature requirement and optionally one key digest | 4 or 36 |
| OpenFGBL | Boot policy byte and zero, one or two key digests | 3, 35 or 67 |

Airbreak reports the combined flag as unknown when FGBL and CONF/APPL have
different requirements. The OpenFGBL policy bits in ascending order require
an OTA 0006 signature, require CONF/APPL signatures, prohibit replacement
through 0005 and prohibit replacement through 0006.

## Status values

| Value | Name | Meaning |
|-------|------|---------|
| `0x00` | `OK` | command completed |
| `0x01` | `BadCommand` | command is not implemented |
| `0x02` | `BadLength` | packet or command payload is invalid |
| `0x03` | `BadCrc` | packet CRC does not match |
| `0x04` | `BadVersion` | protocol version is unsupported |
| `0x05` | `BadTarget` | target ID is unknown |
| `0x06` | `RangeError` | range or required alignment is invalid |
| `0x07` | `ReadFailure` | storage read failed |
| `0x08` | `EraseFailure` | erase or erase verification failed |
| `0x09` | `WriteFailure` | storage programming failed |
| `0x0a` | `VerifyFailure` | programmed data did not match readback |
| `0x0b` | `EntryTimeout` | AirCANnect did not enter service mode in time |
| `0x0c` | `DecodeFailure` | compressed data is invalid or has the wrong raw length |
| `0x0d` | `Busy` | AirCANnect service channel is in use by another connection |

Bootloaders may define additional status values starting at `0x0e`. A client MUST treat
every unknown nonzero status as command failure.

## Error mapping

The 0.16.0 service reports the first error reached in its validation order.
Malformed ISO-TP or a packet too short to contain the service header and CRC
produces no service response.

### General packet validation

| Condition | Result |
|-----------|--------|
| complete packet size differs from `8 + payload_length + 2` | `BadLength`, if magic is valid. Otherwise no response |
| magic is not `0xa5` | no response |
| protocol version is not 2 | `BadVersion` |
| CRC16 does not match | `BadCrc` |
| request status is not zero | `BadLength` |
| command is not assigned | `BadCommand` |

### Command validation

| Command | Condition | Status |
|---------|-----------|--------|
| INFO | payload is not empty | `BadLength` |
| READ | payload size is not 7 bytes | `BadLength` |
| READ | length is zero or greater than 4085 | `BadLength` |
| READ | target is unknown | `BadTarget` |
| READ | requested range is outside the target | `RangeError` |
| READ | `RTCB` offset or length is not 4-byte aligned | `RangeError` |
| READ | driver refuses access or the read fails | `ReadFailure` |
| ERASE | payload size is not 9 bytes | `BadLength` |
| ERASE | target is unknown | `BadTarget` |
| ERASE | target is `BKPS`, `SRAM`, or `RTCB` | `BadTarget` |
| ERASE | requested range is outside the target | `RangeError` |
| ERASE | `FGCB` length is not 128 KiB or address is not sector-aligned | `RangeError` |
| ERASE | `FGCB` erase or erased-state verification fails | `EraseFailure` |
| ERASE | `SPIN` length/alignment is not an aligned 4 KiB or 64 KiB block | `EraseFailure` |
| ERASE | `SPIN` erase or erased-state verification fails | `EraseFailure` |
| WRITE | payload contains no data or data exceeds 4080 bytes | `BadLength` |
| WRITE | target is unknown | `BadTarget` |
| WRITE | requested range is outside the target | `RangeError` |
| WRITE | `RTCB` offset or data length is not 4-byte aligned | `RangeError` |
| WRITE | `FGCB` address or data length is not 32-byte aligned | `RangeError` |
| WRITE | driver refuses programming, programming fails, or readback fails | `WriteFailure` |
| WRITE | readback data differs from request data | `VerifyFailure` |
| RESET | payload is not empty | `BadLength` |
| READ_LZ4 | payload size is not 7 bytes | `BadLength` |
| READ_LZ4 | raw length is zero or greater than 4080 | `BadLength` |
| READ_LZ4 | target or range is invalid | same result as READ |
| READ_LZ4 | storage transfer fails | `ReadFailure` |
| WRITE_LZ4 | metadata, raw length, or encoded length is invalid | `BadLength` |
| WRITE_LZ4 | target or range is invalid | same result as WRITE |
| WRITE_LZ4 | block does not decode to the declared raw length | `DecodeFailure` |
| WRITE_LZ4 | programming or readback fails | same result as WRITE |
| SECURITY_INFO | payload is neither empty nor a single `0x01` byte | `BadLength` |

If response transmission itself fails, the service cannot report a status.
RESET requests the MCU reset only after its successful response has completed
CAN transmission.

## Implementation checklist

A conforming client MUST meet all of the following requirements.

1. Serialize all integers little-endian.
2. Select a 16-bit sequence per transaction.
3. Reject responses with a different command or sequence.
4. Validate packet length, magic, version, and CRC before using the payload.
5. Obey Flow Control `BS` and `STmin` when using direct CAN.
6. Enforce target bounds and erase/program alignment before mutation.
7. Issue only one request at a time and treat timeouts as an unknown result.
