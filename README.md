# LoRa sensor network with over-the-air firmware updates

A Raspberry Pi 5 polls STM32F446RE sensor nodes over a 433 MHz LoRa link. Each node returns a temperature or three-axis acceleration reading when addressed. The same pair of Ra-02 radios can carry a new application image to a selected node. The Pi records telemetry in SQLite and provides a Streamlit dashboard for viewing readings, managing nodes and uploading firmware.

## System architecture

```mermaid
flowchart TD
    UI["Streamlit dashboard"] <-->|Readings, configuration and update jobs| DB[(SQLite)]
    DB <--> GW["Raspberry Pi 5 gateway"]
    GW <-->|SPI0| R["Gateway Ra-02"]
    R <-->|433 MHz LoRa| N1["Node 1 · Ra-02 and STM32F446RE"]
    R <-->|433 MHz LoRa| N2["Node 2 · Ra-02 and STM32F446RE"]
    N1 <-->|I²C1| TMP["TMP102 temperature sensor"]
    N2 <-->|SPI2| BMA["BMA400 accelerometer"]
```

The gateway controls the radio from one process and polls one node at a time. The dashboard runs in a second process. SQLite connects the two, so viewing a chart and uploading a firmware file use the same interface while radio access stays with the gateway.

## Hardware and wiring

The lab setup uses a Raspberry Pi 5 with a 5 V power supply and STM32 Nucleo-F446RE boards powered from laptop USB. Each Ra-02 uses a 3.3 V supply and shares ground with its host. Raspberry Pi GPIO numbers below use BCM numbering.

| Ra-02 signal | Raspberry Pi 5 gateway | STM32 node |
|---|---|---|
| VCC | 3.3 V, header pin 1 | 3.3 V |
| GND | Ground, pin 6 | GND |
| SCK | GPIO11, pin 23 | PA5, SPI1 SCK |
| MISO | GPIO9, pin 21 | PA6, SPI1 MISO |
| MOSI | GPIO10, pin 19 | PA7, SPI1 MOSI |
| NSS / CS | **GPIO5, pin 29**, software-controlled | PB6 |
| RESET | GPIO25, pin 22 | PB0 |
| DIO0 | Receive status polled over SPI | PB1 / EXTI1, with direct status polling in the application |

| Peripheral | STM32 connections |
|---|---|
| TMP102 | PB8 = I²C1 SCL, PB9 = I²C1 SDA. ADD0 at ground selects 7-bit address `0x48`. |
| BMA400 | PC7 = SPI2 SCK, PC1 = MOSI, PC2 = MISO, PC3 = CS. The accelerometer and Ra-02 use separate SPI peripherals. |
| LED test output | PA10 |
| ST-LINK serial console | PA2 = USART2 TX, PA3 = USART2 RX, 115200 baud, 8N1 |

Both ends use **433 MHz, SF7, 125 kHz bandwidth, coding rate 4/5, an eight-symbol preamble, explicit headers, sync word `0x12` and hardware payload CRC**. The network uses a custom poll-and-response protocol over raw LoRa.

## Repository layout

| Location | What it contains |
|---|---|
| [gateway/receiver.py](RPi/ESD_Lora2/gateway/receiver.py) | Configures the gateway radio, schedules polls, validates replies, stores telemetry and claims OTA jobs |
| [gateway/ota.py](RPi/ESD_Lora2/gateway/ota.py) | Splits firmware into chunks, builds OTA frames and matches acknowledgements |
| [dashboard/appNew.py](RPi/ESD_Lora2/dashboard/appNew.py) | Live node list, reading history, charts, node configuration and firmware upload |
| [shared/](RPi/ESD_Lora2/shared/) | OTA job queue and per-node sensor configuration |
| [lora_link/](STM/Final%20Cube%20IDE%20Projects/Final%20Cube%20IDE%20Projects/lora_link/) | STM32CubeIDE application project, sensor and radio drivers, startup code and application linker |
| [Bootloader project](STM/Final%20Cube%20IDE%20Projects/Final%20Cube%20IDE%20Projects/STM32F446_LoRa_OTA_Bootloader_Node2_IdentityFix/) | Resident LoRa bootloader, Flash programming, image validation and application handoff |
| [Application entry points](STM/final%20application%20main%20files/final%20main%20codes/) | Final TMP102, BMA400 and LED application main files |
| [Application binaries](STM/final%20bin%20files/ESD_BINS/ESD_BINS/) | Ready-to-transfer application images |

## Getting started

### 1. Provision each STM32

1. Import the bootloader project into STM32CubeIDE. Select the board's address in both `BOOTLOADER_NODE_ID_VALUE` in `Core/Src/main.c` and `OTA_TARGET_NODE_ID` in `Core/Inc/bootloader_config.h`. Use `1` for the temperature node and `2` for the accelerometer node in the setup above.
2. Build the bootloader with its supplied Flash linker script and program it through ST-LINK. On reset, a board without a validated application enters LoRa recovery and waits for its first firmware transfer.
3. Use one of the supplied application binaries for the first OTA transfer. To build a variant from source, use its final application main file as `Core/Src/main.c` in the `lora_link` project and build with that project's Flash linker script. It links the application's vector table at `0x08020000`.

### 2. Start the Raspberry Pi services

Enable SPI on the Pi using `sudo raspi-config` under **Interface Options → SPI**. From the repository root on the Pi, create a Python environment and install both sets of dependencies.

```bash
cd RPi/ESD_Lora2
python3 -m venv .venv
.venv/bin/python -m pip install -r gateway/requirements.txt -r dashboard/requirements.txt
```

Start the dashboard first.

```bash
.venv/bin/streamlit run dashboard/appNew.py
```

In a second terminal, from the same `RPi/ESD_Lora2` directory, start the gateway.

```bash
.venv/bin/python gateway/receiver.py
```

Open the address printed by Streamlit. In **Manage nodes**, register or check the following channel layouts. In **OTA transfer**, choose the node, select its application binary and click **Start OTA transfer**. After the firmware starts, readings appear under **Nodes**.

| Application | Typical node ID | Channels | Decimal places | Displayed units |
|---|---:|---:|---|---|
| TMP102 | 1 | 1 | `[2]` | °C |
| BMA400 | 2 | 3 | `[0, 0, 0]` | mg for X, Y and Z, where 1000 mg = 1 g |
| LED test | 1 or 2 | 3 | `[0, 0, 0]` | Three zero-valued test channels |

## STM32 applications

| Image | How it works |
|---|---|
| `tmp_final.bin` | Reads two bytes from TMP102 register `0x00` over I²C at 100 kHz. The driver extracts a signed 12-bit value with a resolution of 0.0625 °C. The application rounds the result to hundredths of a degree and sends one signed 16-bit integer. |
| `bma_final_final.bin` | Checks the BMA400 chip ID, selects normal mode, ±2 g range and 100 Hz output. On a poll it reads the six axis bytes in a single SPI burst, converts the signed 12-bit results to mg and sends three signed 16-bit integers in X, Y, Z order. |
| `led_blink_final_final.bin` | Toggles PA10 every 500 ms and returns three zero words on a poll. The LED provides a visible indication that the replacement application is running. |

Each application reads the board identity from the bootloader's Flash record. On reception, it checks for an addressed OTA START before processing normal telemetry. A valid poll for its own ID triggers a 20 ms response delay, followed by a reading and a reply carrying the poll sequence.

## Telemetry protocol

Multibyte application fields use little-endian order. The Raspberry Pi radio driver prepends a four-byte RadioHead-compatible header to polls. The STM32 writes a telemetry response beginning directly with `A5 5A`. The gateway uses `with_header=True` to preserve those first bytes.

| Direction | Radio payload in transmission order |
|---|---|
| Pi → node | `FF FF 00 00 · A5 5A · version · 01 · node ID · sequence (2 B)` |
| Node → Pi | `A5 5A · version · 02 · node ID · sequence (2 B) · payload length · sensor data` |

For example, the following exchange represents a temperature of **26.25 °C** from node 1.

```text
Poll      FF FF 00 00  A5 5A  01 01  01  28 02
Response               A5 5A  01 02  01  28 02  02  41 0A
```

`28 02` encodes sequence 552. In the reply, `02` declares two sensor bytes and `41 0A` encodes 2625. The dashboard applies the node's two decimal places to display 26.25 °C.

The Pi validates sync, version, response type, node ID, sequence and payload length. For a configured node it expects two bytes per channel. It stores the signed readings, UTC timestamp, sequence and RSSI in `data/node_registry.sqlite3`. Each poll gets up to three attempts with a two-second response window per attempt. The node list refreshes from the database each cycle.

## Over-the-air firmware updates

The gateway transfers a **raw application binary linked for Flash address `0x08020000`**. Firmware moves through four stages.

1. **Queue and enter recovery.** The dashboard stores the binary and target ID in SQLite. The gateway finishes its current poll, claims the job and sends START. A running application recognizes its ID, writes `0xA5A55A5A` to RTC backup register `BKP0R`, and resets. The resident bootloader consumes the marker and listens for the gateway's repeated START. A board already in recovery can accept the first START.
2. **Erase and transfer.** The bootloader accepts the advertised size, image CRC32 and chunk size, erases sectors 5–7 and acknowledges START. The Pi slices the file into 128-byte chunks and waits for an ACK after each. The last chunk contains the remaining bytes.
3. **Reconstruct in Flash.** Each DATA frame carries its sequence and byte offset. The bootloader requires the expected sequence and offset, writes the payload to `0x08020000 + offset`, verifies the programmed words by readback, and updates its running CRC32. A repeated last chunk is acknowledged once more without a second Flash write.
4. **Verify and boot.** END supplies the total size and CRC32. The bootloader verifies the received byte count, streaming CRC32, CRC32 read from Flash and application vectors. It writes the image metadata with the valid marker last, acknowledges END and resets. On the next boot it sets `SCB->VTOR` to the application vector table, loads the application's stack pointer and branches to its reset handler.

The dashboard shows acknowledged DATA bytes as progress. **Complete** means the Pi received the successful END acknowledgement. The next sensor response or the PA10 blink provides an application-level check.

### OTA frame format

```text
FF FF 00 00 | node ID | A5 5A | type | sequence | offset | length | payload | CRC16
     4 B         1 B      2 B    1 B      2 B       4 B     1 B      L B      2 B
```

| Type | Sequence and offset | Payload |
|---|---|---|
| `0x01` START | Both zero | Image size (4 B), image CRC32 (4 B), chunk size (2 B) |
| `0x02` DATA | Zero-based chunk index and byte offset | 1–128 firmware bytes |
| `0x03` END | Number of DATA frames and original file size | Image size (4 B), image CRC32 (4 B) |
| `0x80` ACK | Echo of the request sequence and offset | Acknowledged request type (1 B), status (1 B). Zero means success. |

The SX1278 checks the radio payload CRC. The OTA software adds **CRC-16/CCITT-FALSE** over the bytes from type through payload and **IEEE CRC32** over the whole unpadded binary. The Pi allows up to six attempts per frame, with ACK windows of 30 s for START, 5 s for DATA and 10 s for END.

For the supplied 32,532-byte TMP102 image, the transfer comprises 254 full DATA frames and a final 20-byte DATA frame. The last chunk starts at file offset `0x7F00` and is written at `0x08027F00`.

## STM32 Flash layout

| Region | Inclusive address range | Purpose |
|---|---|---|
| Bootloader code, sectors 0–3 | `0x08000000–0x0800FFEF` | Reset vectors, radio recovery and application validation |
| Board identity, end of sector 3 | `0x0800FFF0–0x0800FFFF` | 16-byte record containing two magic words, the board ID and its complement |
| Metadata, sector 4 | `0x08010000–0x0801FFFF` | First 24 bytes hold the application magic, size, CRC32, version, node ID and valid marker |
| Application, sectors 5–7 | `0x08020000–0x0807FFFF` | 384 KiB for the application vector table, code, constants and initial data |

The bootloader linker keeps the identity in its own 16-byte section. The application linker places the vector table at the start of sector 5 and assigns runtime data and stack to SRAM. This layout lets the same node retain its radio address when switching between the sensor and LED applications.
