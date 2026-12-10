"""SQLite handoff between the dashboard and the LoRa gateway."""

MAX_FIRMWARE_BYTES = 384 * 1024
OTA_NODE_IDS = (0x01, 0x02)


def initialize(conn):
    conn.execute("""
        CREATE TABLE IF NOT EXISTS ota_transfers (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            uid INTEGER NOT NULL,
            filename TEXT NOT NULL,
            size INTEGER NOT NULL,
            firmware BLOB,
            status TEXT NOT NULL DEFAULT 'Queued',
            bytes_sent INTEGER NOT NULL DEFAULT 0,
            message TEXT NOT NULL DEFAULT ''
        )
    """)
    conn.execute("""
        CREATE UNIQUE INDEX IF NOT EXISTS ota_one_pending_per_node
        ON ota_transfers(uid) WHERE status IN ('Queued', 'Transferring')
    """)


def enqueue(conn, uid, filename, firmware):
    if uid not in OTA_NODE_IDS:
        raise ValueError("STM32 OTA requires node ID 1 or 2.")
    if not 0 < len(firmware) <= MAX_FIRMWARE_BYTES:
        raise ValueError("Firmware must be between 1 byte and 384 KiB.")
    result = conn.execute("""
        INSERT INTO ota_transfers (uid, filename, size, firmware)
        SELECT uid, ?, ?, ? FROM nodes WHERE uid = ?
        ON CONFLICT DO NOTHING
    """, (filename, len(firmware), firmware, uid))
    return result.rowcount == 1


def claim_next(conn):
    result = conn.execute("""
        UPDATE ota_transfers SET status = 'Transferring'
        WHERE id = (
            SELECT id FROM ota_transfers WHERE status = 'Queued'
            ORDER BY id LIMIT 1
        )
        RETURNING id, uid, firmware
    """)
    return result.fetchall()
