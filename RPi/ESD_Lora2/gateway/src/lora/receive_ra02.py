import argparse
import time


def main() -> None:
    parser = argparse.ArgumentParser(description="Receive LoRa packets with an RA-02.")
    parser.add_argument(
        "--frequency",
        type=float,
        required=True,
        help="radio frequency in MHz; RA-02 supports approximately 410-525 MHz",
    )
    args = parser.parse_args()
    if not 410 <= args.frequency <= 525:
        parser.error("RA-02 frequency must be between 410 and 525 MHz")

    import adafruit_rfm9x
    import board
    import busio
    import digitalio

    spi = busio.SPI(board.SCK, MOSI=board.MOSI, MISO=board.MISO)
    chip_select = digitalio.DigitalInOut(board.D17)
    reset = digitalio.DigitalInOut(board.D25)
    radio = adafruit_rfm9x.RFM9x(spi, chip_select, reset, args.frequency)

    print(f"Listening for LoRa packets at {args.frequency:g} MHz. Press Ctrl-C to stop.")
    while True:
        packet = radio.receive(timeout=1.0)
        if packet is not None:
            text = packet.decode("utf-8", errors="replace")
            print(
                f"{time.strftime('%Y-%m-%d %H:%M:%S')} "
                f"RSSI={radio.last_rssi} dBm payload={text!r} hex={packet.hex()}",
                flush=True,
            )


if __name__ == "__main__":
    main()
