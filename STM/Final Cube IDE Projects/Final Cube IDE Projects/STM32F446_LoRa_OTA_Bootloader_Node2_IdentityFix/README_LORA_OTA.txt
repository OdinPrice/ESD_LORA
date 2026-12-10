STM32F446RE LoRa OTA Bootloader (BMA400 node / Node ID 0x02)
=============================================================

This project is based on the supplied STM32F446_LoRa_OTA_Bootloader_Node2 project and the exact
LoRa driver from the supplied BMA400 application. The existing Flash layout,
CRC32 validation, vector validation, metadata commit, and runtime-update
backup-register check are retained. UART is no longer the OTA transport.

HARDWARE
--------
RA-02 / SX1278 to NUCLEO-F446RE:
  SCK   -> PA5 (SPI1_SCK)
  MISO  -> PA6 (SPI1_MISO)
  MOSI  -> PA7 (SPI1_MOSI)
  NSS   -> PB6 (GPIO output)
  RESET -> PB0 (GPIO output)
  DIO0  -> not required by polling receive driver

SPI1: master, 8-bit, mode 0, software NSS, prescaler 16 (same as app).
Radio: 433 MHz, SF7, BW125 kHz, CR 4/5, preamble 8, sync word 0x12,
hardware CRC enabled, +17 dBm.

PACKET WRAPPER
--------------
Every LoRa payload is exactly:
  FF FF 00 00 | NODE_ID | OTA_FRAME

This preserves the 4-byte prefix already expected by the supplied BMA400
application's Raspberry Pi packet format. NODE_ID is 0x02 for this image.
The bootloader silently ignores packets addressed to another node. ACKs use
the same prefix and node ID.

OTA_FRAME:
  A5 5A | type:u8 | sequence:u16 LE | offset:u32 LE | length:u8 |
  payload[length] | CRC16:u16 LE

CRC16 is CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflection,
final XOR 0), calculated over type through payload only. SX1278 hardware
CRC is separately enabled. Maximum DATA payload is 128 bytes; maximum
complete LoRa payload including wrapper is 145 bytes.

PACKET TYPES
------------
  0x01 OTA_START: payload image_size:u32 LE, image_crc32:u32 LE, chunk_size:u16 LE
  0x02 OTA_DATA : payload is firmware bytes (1..128 bytes)
  0x03 OTA_END  : payload image_size:u32 LE, image_crc32:u32 LE
  0x80 ACK      : payload acknowledged_type:u8, status:u8 (0 = accepted)

IMPORTANT SEQUENCE CONVENTION (matches existing ota_uart_sender.py and receiver):
  OTA_START sequence=0, offset=0
  First OTA_DATA sequence=0, offset=0
  Second OTA_DATA sequence=1, offset=chunk_size
  Third OTA_DATA sequence=2, offset=2*chunk_size
  ...
  OTA_END sequence=number_of_DATA_chunks, offset=image_size

The first DATA sequence is 0, not 1. The previous informal packet explanation
that said DATA starts at sequence 1 was inconsistent with the supplied working
UART sender/receiver; this implementation follows the actual sender/receiver.

ACK echoes the request sequence and offset. The node ACKs a DATA packet only
after Flash programming and readback succeed. A repeated last DATA packet
with identical sequence, offset, length and contents is re-ACKed without a
second Flash write. A bad CRC or malformed packet is silently dropped so the
Pi retries it.

TRANSFER
--------
Use stop-and-wait: send START, wait for ACK; then send one DATA and wait for
its ACK before sending the next; finally send END and wait for final ACK.
Retry the exact same frame (same sequence and offset) on timeout. Suggested
timeouts: START 30 s (Flash erase), DATA 5 s, END 10 s.

BUILD / TEST NOTES
------------------
This package is deliberately in SAFE LINK-TEST MODE by default:
  OTA_LORA_LINK_TEST_ONLY = 1

In this mode, a valid OTA_START is acknowledged, but application Flash is NOT
erased or programmed. OTA_DATA and OTA_END receive NO_SESSION status. This
allows the Pi/RA-02 packet and ACK path to be verified without risking the
currently installed application.

1. Import this folder into STM32CubeIDE as an existing project.
2. Build. Generated Debug/Release build directories were removed so CubeIDE
   regenerates build metadata including LoRa.c, ota_lora_receiver.c and the
   added STM32 HAL SPI driver source.
3. Keep the board powered and the RA-02 connected. If LoRa initialization
   fails, the bootloader remains in recovery and retries initialization.
4. Send only OTA_START to node 0x02 and confirm that the Pi receives a valid
   ACK with status 0. Repeated START packets should be ACKed again.
5. After the radio link is verified, set OTA_LORA_LINK_TEST_ONLY to 0 in
   Core/Inc/ota_lora_receiver.h, rebuild and then perform the complete OTA.
   In that full-update build, OTA_START erases application sectors 5-7.

LED NOTE
--------
PA5 is SPI1_SCK in this project, so the Nucleo LD2 LED on PA5 is unavailable
while the radio is connected. The bootloader does not configure PA5 as an LED. PC8 is set high only after final image CRC,
vector validation and metadata commit succeed.

SAFETY / LIMITATION
-------------------
This is a single application slot. A failed/interrupted transfer can leave
the previous application erased, but the bootloader remains in Flash and can
receive a complete image again. It does not provide rollback to an old image.

The changed C source files passed host GCC syntax-only checks against the
project's STM32 HAL/CMSIS headers. This is not an ARM cross-build or a link
check. The project has not been compiled in the user's STM32CubeIDE or
hardware-tested in this environment.


DEBUG UART OUTPUT
USART2 is configured for 115200 baud, 8 data bits, no parity, 1 stop bit.
On the Nucleo-F446RE this is normally routed through the ST-LINK Virtual COM Port.
Connect a serial terminal to the board's ST-LINK COM port at 115200 8-N-1.
Debug messages include boot selection, SPI initialization, LoRa initialization,
received packet bytes, and whether an ACK was transmitted.
