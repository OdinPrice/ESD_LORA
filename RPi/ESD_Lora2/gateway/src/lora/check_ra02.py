import time

import board
import digitalio
import spidev


VERSION_REGISTER = 0x42
SX1278_VERSION = 0x12


def main() -> int:
    reset = digitalio.DigitalInOut(board.D25)
    spi = spidev.SpiDev()
    spi_open = False
    try:
        reset.switch_to_output(value=False)
        time.sleep(0.01)
        reset.value = True
        time.sleep(0.01)

        # NSS is wired to CE1, so let the SPI controller drive chip select.
        spi.open(0, 1)
        spi_open = True
        spi.mode = 0
        spi.max_speed_hz = 500_000
        version = spi.xfer2([VERSION_REGISTER, 0x00])[1]
    finally:
        if spi_open:
            spi.close()
        reset.deinit()

    print(f"SX127x RegVersion (0x42): 0x{version:02X}")
    if version == SX1278_VERSION:
        print("PASS: RA-02/SX1278 is responding over SPI.")
        return 0

    print(f"FAIL: expected 0x{SX1278_VERSION:02X}; check power and wiring.")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
