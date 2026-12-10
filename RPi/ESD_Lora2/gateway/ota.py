"""Carry the STM32 bootloader's UART frames inside addressed LoRa packets."""

import binascii
import struct
import time
import zlib

from shared.ota import MAX_FIRMWARE_BYTES, OTA_NODE_IDS

SYNC = b"\xA5\x5A"
RADIO_PREFIX = b"\xFF\xFF\x00\x00"
STM32_HEADER = struct.Struct("<BHIB")
STM32_START, STM32_DATA, STM32_END, STM32_ACK = 0x01, 0x02, 0x03, 0x80
CHUNK_SIZE = 128
ACK_TIMEOUTS = {STM32_START: 30.0, STM32_DATA: 5.0, STM32_END: 10.0}
ATTEMPTS = 6


class TransferError(Exception):
    pass


def make_frame(kind, sequence, offset, payload):
    if len(payload) > CHUNK_SIZE:
        raise ValueError("OTA frame payload exceeds 128 bytes.")
    body = STM32_HEADER.pack(kind, sequence, offset, len(payload)) + payload
    return SYNC + body + struct.pack("<H", binascii.crc_hqx(body, 0xFFFF))


def parse_frame(frame):
    if len(frame) < 12 or frame[:2] != SYNC:
        return None
    kind, sequence, offset, length = STM32_HEADER.unpack_from(frame, 2)
    if length > CHUNK_SIZE or len(frame) != 12 + length:
        return None
    if binascii.crc_hqx(frame[2:-2], 0xFFFF) != int.from_bytes(frame[-2:], "little"):
        return None
    return kind, sequence, offset, frame[10:-2]


def exchange(radio, uid, kind, sequence, offset, payload):
    node_id = bytes([uid])
    frame = node_id + make_frame(kind, sequence, offset, payload)
    expected = RADIO_PREFIX + node_id
    for _ in range(ATTEMPTS):
        # RFM9x prepends these four bytes; frame starts with the node ID.
        radio.send(
            frame, keep_listening=True, destination=RADIO_PREFIX[0],
            node=RADIO_PREFIX[1], identifier=RADIO_PREFIX[2], flags=RADIO_PREFIX[3],
        )
        deadline = time.monotonic() + ACK_TIMEOUTS[kind]
        while (remaining := deadline - time.monotonic()) > 0:
            raw = radio.receive(with_header=True, timeout=min(0.5, remaining))
            if raw is None or not raw.startswith(expected):
                continue
            ack = parse_frame(raw[len(expected):])
            if ack is None:
                continue
            ack_type, ack_sequence, ack_offset, data = ack
            if (ack_type, ack_sequence, ack_offset) != (STM32_ACK, sequence, offset):
                continue
            if len(data) != 2 or data[0] != kind:
                continue
            if data[1]:
                raise TransferError(
                    f"STM32 rejected frame 0x{kind:02X}, sequence {sequence} "
                    f"(status {data[1]})."
                )
            return
    raise TransferError(f"No STM32 ACK for frame 0x{kind:02X}, sequence {sequence}.")


def send_firmware(radio, uid, firmware, on_progress):
    if uid not in OTA_NODE_IDS:
        raise TransferError("STM32 OTA requires node ID 1 or 2.")
    size = len(firmware)
    if not 0 < size <= MAX_FIRMWARE_BYTES:
        raise TransferError("Firmware must be between 1 byte and 384 KiB.")

    crc = zlib.crc32(firmware)
    exchange(
        radio, uid, STM32_START, 0, 0,
        struct.pack("<IIH", size, crc, CHUNK_SIZE),
    )
    offsets = range(0, size, CHUNK_SIZE)
    for sequence, offset in enumerate(offsets):
        chunk = firmware[offset:offset + CHUNK_SIZE]
        exchange(radio, uid, STM32_DATA, sequence, offset, chunk)
        on_progress(offset + len(chunk))

    exchange(
        radio, uid, STM32_END, len(offsets), size,
        struct.pack("<II", size, crc),
    )
