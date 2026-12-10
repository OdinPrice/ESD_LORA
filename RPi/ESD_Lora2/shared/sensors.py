"""Per-node sensor layout shared by the dashboard and gateway."""

import json

MAX_SENSORS = 121  # Two bytes per reading plus radio and telemetry headers.
MAX_DECIMAL_PLACES = 5  # Wire values are signed 16-bit integers.


def initialize(conn):
    conn.execute("""
        CREATE TABLE IF NOT EXISTS node_sensor_config (
            uid INTEGER PRIMARY KEY,
            decimal_places TEXT NOT NULL
        )
    """)


def load_decimal_places(value):
    return json.loads(value) if value is not None else []


def save_configuration(conn, uid, decimal_places):
    if decimal_places:
        conn.execute("""
            INSERT INTO node_sensor_config (uid, decimal_places)
            VALUES (?, ?)
            ON CONFLICT(uid) DO UPDATE SET decimal_places = excluded.decimal_places
        """, (uid, json.dumps(decimal_places)))
    else:
        conn.execute("DELETE FROM node_sensor_config WHERE uid = ?", (uid,))
