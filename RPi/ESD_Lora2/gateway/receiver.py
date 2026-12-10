
import time
import json
import sqlite3
import sys
import fcntl
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path

import board
import busio
import digitalio
import adafruit_rfm9x


# ==========================================
# CONFIGURATION
# ==========================================

BASE_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE_DIR))
from gateway.ota import send_firmware
from shared import ota, sensors

DB_PATH = BASE_DIR / "data" / "node_registry.sqlite3"

FREQUENCY = 433.0
SX1278_MODEM_CONFIG_1 = 0x1D
SX1278_SYNC_WORD = 0x39

POLL_TIMEOUT = 2.0
POLL_RETRIES = 3
NODE_DELAY = 1.0
CYCLE_DELAY = 1.0

BYTE_ORDER = "little"

START = b"\xA5\x5A"
VERSION = 0x01

T_POLL = 0x01
T_RESPONSE = 0x02


# ==========================================
# DATABASE
# ==========================================

def db_connect():
    conn = sqlite3.connect(DB_PATH, timeout=10)
    conn.execute("PRAGMA busy_timeout=10000")
    return conn


def init_database():
    DB_PATH.parent.mkdir(parents=True, exist_ok=True)

    with closing(db_connect()) as conn, conn:
        conn.execute("PRAGMA journal_mode=WAL")

        conn.execute("""
            CREATE TABLE IF NOT EXISTS nodes (
                uid INTEGER PRIMARY KEY
                    CHECK(uid BETWEEN 1 AND 254),
                name TEXT NOT NULL
            )
        """)

        # Prevent using a legacy TEXT UID database.
        # The dashboard performs the migration.
        columns = conn.execute(
            "PRAGMA table_info(nodes)"
        ).fetchall()

        uid_type = next(
            (row[2].upper() for row in columns
             if row[1] == "uid"),
            None
        )

        if uid_type != "INTEGER":
            raise RuntimeError(
                "Legacy node database detected. "
                "Start the dashboard once to migrate it."
            )

        conn.execute("""
            CREATE TABLE IF NOT EXISTS sensor_readings (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                uid INTEGER NOT NULL,
                sequence INTEGER NOT NULL,
                timestamp TEXT NOT NULL,
                sensor_values TEXT NOT NULL,
                rssi INTEGER
            )
        """)

        conn.execute("""
            CREATE INDEX IF NOT EXISTS idx_readings_uid_id
            ON sensor_readings(uid, id)
        """)
        ota.initialize(conn)
        sensors.initialize(conn)


def get_registered_nodes():
    with closing(db_connect()) as conn:
        rows = conn.execute("""
            SELECT nodes.uid, name, decimal_places
            FROM nodes LEFT JOIN node_sensor_config USING (uid)
            ORDER BY nodes.uid
        """).fetchall()

    return [
        (uid, name, len(sensors.load_decimal_places(config)))
        for uid, name, config in rows
    ]


def store_sensor_data(uid, seq, values, rssi):
    timestamp = datetime.now(
        timezone.utc
    ).isoformat()

    with closing(db_connect()) as conn, conn:
        conn.execute("""
            INSERT INTO sensor_readings (
                uid,
                sequence,
                timestamp,
                sensor_values,
                rssi
            )
            SELECT uid, ?, ?, ?, ?
            FROM nodes
            WHERE uid = ?
        """, (
            seq,
            timestamp,
            json.dumps(values),
            rssi,
            uid
        ))


# ==========================================
# LORA INITIALIZATION
# ==========================================

def init_lora():
    spi = busio.SPI(
        board.SCK,
        MOSI=board.MOSI,
        MISO=board.MISO
    )

    cs = digitalio.DigitalInOut(board.D5)
    reset = digitalio.DigitalInOut(board.D25)

    radio = adafruit_rfm9x.RFM9x(
        spi, cs, reset, FREQUENCY
    )

    radio.spreading_factor = 7
    radio.signal_bandwidth = 125000
    radio.coding_rate = 5
    radio.preamble_length = 8
    radio.enable_crc = True
    # The driver has no public setters for these SX1278 register fields.
    radio._write_u8(SX1278_SYNC_WORD, 0x12)
    modem_config = radio._read_u8(SX1278_MODEM_CONFIG_1)
    radio._write_u8(SX1278_MODEM_CONFIG_1, modem_config & 0xFE)

    return radio


# ==========================================
# PACKET FUNCTIONS
# ==========================================

def build_poll(node, seq):
    return bytes([
        0xA5,
        0x5A,
        VERSION,
        T_POLL,
        node,
        seq & 0xFF,
        (seq >> 8) & 0xFF
    ])


def parse_response(raw, node, seq):
    raw = bytes(raw)

    i = raw.find(START)

    if i < 0 or len(raw) - i < 8:
        return None

    frame = raw[i:]

    if frame[2] != VERSION:
        return None

    if frame[3] != T_RESPONSE:
        return None

    if frame[4] != node:
        return None

    received_seq = frame[5] | (frame[6] << 8)

    if received_seq != seq:
        return None

    length = frame[7]

    if len(frame) < 8 + length:
        return None

    return frame[8:8 + length]


# ==========================================
# POLLING
# ==========================================

def poll(radio, node, seq, timeout=POLL_TIMEOUT, retries=POLL_RETRIES):
    for attempt in range(retries):

        radio.send(
            build_poll(node, seq),
            keep_listening=True
        )

        deadline = time.monotonic() + timeout

        while time.monotonic() < deadline:
            raw = radio.receive(
                with_header=True,
                timeout=0.5
            )

            if raw is None:
                continue

            payload = parse_response(
                raw, node, seq
            )

            if payload is not None:
                rssi = radio.last_rssi
                return payload, rssi

        print(
            f"Node {node}: timeout "
            f"({attempt + 1}/{retries})"
        )

    return None, None


# ==========================================
# SENSOR DECODING
# ==========================================

def decode_words(payload):
    values = [
        int.from_bytes(
            payload[i:i + 2],
            BYTE_ORDER,
            signed=True
        )
        for i in range(0, len(payload) - 1, 2)
    ]

    if len(payload) % 2:
        values.append(payload[-1])

    return values


# ==========================================
# MAIN LOOP
# ==========================================

def update_transfer(transfer_id, *, status=None, message="", progress=None):
    with closing(db_connect()) as conn, conn:
        if status is None:
            conn.execute("""
                UPDATE ota_transfers SET bytes_sent = ? WHERE id = ?
            """, (progress, transfer_id))
        else:
            conn.execute("""
                UPDATE ota_transfers SET status = ?, message = ?, firmware = NULL
                WHERE id = ?
            """, (status, message, transfer_id))


def process_ota(radio):
    with closing(db_connect()) as conn, conn:
        jobs = ota.claim_next(conn)
    if not jobs:
        return False

    transfer_id, uid, firmware = jobs[0]
    print(f"Starting OTA transfer {transfer_id} to node {uid}")
    try:
        send_firmware(
            radio, uid, firmware,
            lambda sent: update_transfer(transfer_id, progress=sent),
        )
    except (Exception, KeyboardInterrupt) as error:
        message = str(error) or "Gateway interrupted the transfer."
        update_transfer(transfer_id, status="Failed", message=message)
        print(f"OTA transfer {transfer_id} failed: {message}")
        if isinstance(error, KeyboardInterrupt):
            raise
    else:
        update_transfer(transfer_id, status="Complete", message="STM32 acknowledged OTA_END.")
        print(f"OTA transfer {transfer_id} completed")
    return True


def run_gateway():
    init_database()
    with closing(db_connect()) as conn, conn:
        conn.execute("""
            UPDATE ota_transfers
            SET status = 'Failed', message = 'Gateway restarted during transfer.',
                firmware = NULL
            WHERE status = 'Transferring'
        """)
    radio = init_lora()

    seq = 0

    print("================================")
    print("       LoRa Gateway Started")
    print("================================")
    print(f"Database: {DB_PATH}")
    print(f"Frequency: {FREQUENCY} MHz")

    try:
        while True:
            try:
                if process_ota(radio):
                    continue

                # Read registered nodes every cycle.
                nodes = get_registered_nodes()

                if not nodes:
                    print("No nodes registered.")
                    time.sleep(5)
                    continue

                print(f"\nRegistered nodes: {len(nodes)}")

                for uid, name, sensor_count in nodes:
                    with closing(db_connect()) as conn:
                        queued = conn.execute("""
                            SELECT 1 FROM ota_transfers WHERE status = 'Queued' LIMIT 1
                        """).fetchone()
                    if queued:
                        break

                    print(f"\nPolling {name} (ID {uid})")

                    payload, rssi = poll(
                        radio, uid, seq
                    )

                    if payload is None:
                        print(f"Node {uid}: No response")
                    elif sensor_count and len(payload) != 2 * sensor_count:
                        print(
                            f"Node {uid}: Expected {sensor_count} sensor values "
                            f"({2 * sensor_count} bytes), received {len(payload)} bytes"
                        )
                    elif payload:
                        values = decode_words(payload)

                        store_sensor_data(
                            uid,
                            seq,
                            values,
                            rssi
                        )

                        print(
                            f"Node {uid} | "
                            f"Values: {values} | "
                            f"RSSI: {rssi} dBm"
                        )
                    else:
                        print(f"Node {uid}: Empty sensor payload")

                    seq = (seq + 1) & 0xFFFF

                    time.sleep(NODE_DELAY)

                time.sleep(CYCLE_DELAY)

            except sqlite3.Error as e:
                print(f"Database error: {e}")
                time.sleep(5)

    except KeyboardInterrupt:
        print("\nGateway stopped.")


def main():
    DB_PATH.parent.mkdir(parents=True, exist_ok=True)
    with DB_PATH.with_suffix(".gateway.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise SystemExit("Another gateway is already running.") from None
        run_gateway()


if __name__ == "__main__":
    main()
