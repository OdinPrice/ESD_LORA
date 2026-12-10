# RA-02 LoRa receiver on Raspberry Pi 5

The RA-02 uses an SX1278 radio and 3.3 V logic. This setup uses SPI0 and CE1
(GPIO7) for chip select.

## Wiring

Connect with the Pi powered off:

| RA-02 pin | Raspberry Pi pin | BCM GPIO |
|---|---:|---:|
| VCC | 3.3 V (physical pin 1) | — |
| GND | Ground (physical pin 6) | — |
| SCK | physical pin 23 | GPIO11 / SCLK |
| MISO | physical pin 21 | GPIO9 / MISO |
| MOSI | physical pin 19 | GPIO10 / MOSI |
| NSS / CS | physical pin 26 | GPIO7 / SPI0 CE1 |
| RESET | physical pin 22 | GPIO25 |

Use a suitable 433 MHz antenna on the radio before powering it. Do not connect
the RA-02 to the Pi's 5 V pin; the module uses 3.3 V power and logic. DIO0 is
not needed by this polling-based receiver.

## Install and run

Run these commands from the repository root. SPI must be enabled in Raspberry
Pi configuration; after enabling it, reboot and confirm `/dev/spidev0.1` exists.

```sh
cd gateway
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python src/lora/receive_ra02.py --frequency 433.0
```

Choose a frequency permitted in your location that exactly matches the
transmitter's frequency. The RA-02's SX1278 covers approximately 410-525 MHz;
this module is not a 868/915 MHz radio. The transmitting node must also use
LoRa (not LoRaWAN unless the receiver implements that protocol) and compatible
LoRa settings, including bandwidth, spreading factor, coding rate, and sync
word. The script prints each received payload as text and hex along with RSSI.

If opening `/dev/spidev0.1` gives a permission error, check the device's group
and add your login user to that group if needed, then log out and back in.
