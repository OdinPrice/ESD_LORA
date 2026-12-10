# STM32 OTA over LoRa

The dashboard queues a 1-byte to 384-KiB firmware binary for registered node
`0x01` (TMP102) or `0x02` (BMA400). ID `0x00` is reserved for the Pi.
The gateway finishes its current sensor poll before transferring and resumes
polling after the transfer succeeds or fails. The dashboard reports bytes
acknowledged by the STM32.

## Radio settings

The SX1278 / RA-02 uses raw point-to-point LoRa at 433 MHz, SF7, 125 kHz
bandwidth, coding rate 4/5, and preamble length 8. It uses sync word `0x12`,
explicit headers, and hardware CRC. The explicit header and sync word are
configured using the modem and sync word registers described in the
[Semtech transceiver datasheet](https://datacapturecontrol.com/docs/datasheets/sx1276-sx1277-sx1278-sx1279-datasheet.pdf).

## Packet format

Each complete radio payload is `FF FF 00 00 | NODE_ID | OTA_FRAME`, including
ACKs. The Pi's RFM9x driver supplies the four-byte prefix, so the sender
passes it only `NODE_ID | OTA_FRAME`. The maximum complete payload is
145 bytes, including the prefix, node ID, and 140-byte frame.

All multibyte fields are little-endian. The OTA frame is
`A5 5A | type:u8 | sequence:u16 | offset:u32 | length:u8 | payload | CRC16:u16`.
CRC-16/CCITT-FALSE covers type through payload.

| Type | Name | Sequence and offset | Payload |
|---|---|---|---|
| `01` | OTA_START | Sequence 0, offset 0 | Image size (u32), image CRC32 (u32), chunk size (u16) |
| `02` | OTA_DATA | Sequence starts at 0, offset is the byte position | 1–128 firmware bytes |
| `03` | OTA_END | Sequence equals the DATA packet count, offset equals image size | Image size (u32), image CRC32 (u32) |
| `80` | ACK | Echo the request's sequence and offset | Request type (u8), status (u8, zero for success) |

The final DATA packet can be shorter than 128 bytes. Offsets, image size, and
CRC32 refer to the original, unpadded binary.

## Acknowledgements

The gateway waits for an ACK from the selected node after START, after each
DATA packet, and after END. The timeout per attempt is 30 seconds for START,
5 seconds for DATA, and 10 seconds for END. On timeout, the gateway sends the
same packet again, up to six attempts total. A matching nonzero ACK status
fails the transfer. The STM32 should acknowledge duplicate packets without
repeating a flash write.

The STM32 bootloader must be listening before the transfer starts.
