
import json
import re
import sqlite3
import sys
from pathlib import Path
from datetime import datetime, timedelta, timezone
from decimal import Decimal
from contextlib import closing

import altair as alt
import pandas as pd
import streamlit as st


# ==========================================
# CONFIGURATION
# ==========================================

BASE_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE_DIR))
from shared import ota, sensors

NODE_DATABASE = (
    BASE_DIR / "data" / "node_registry.sqlite3"
)

OFFLINE_TIMEOUT = 60
SAMPLE_SEQUENCE = -1  # Gateway sequences are unsigned 16-bit values.


# ==========================================
# DATABASE FUNCTIONS
# ==========================================

def db_connect():
    connection = sqlite3.connect(
        NODE_DATABASE, timeout=10
    )
    connection.execute("PRAGMA busy_timeout=10000")
    return connection


def convert_legacy_uid(value):
    text = str(value).strip()

    match = re.fullmatch(
        r"(?:NODE-)?(\d+)",
        text,
        flags=re.IGNORECASE
    )

    if not match:
        raise ValueError(
            f"Cannot convert legacy UID: {value}"
        )

    uid = int(match.group(1))

    if not 1 <= uid <= 254:
        raise ValueError(
            f"Node ID {uid} is outside 1-254"
        )

    return uid


def initialize_database():
    NODE_DATABASE.parent.mkdir(
        parents=True, exist_ok=True
    )

    with closing(db_connect()) as conn:
        conn.execute("PRAGMA journal_mode=WAL")

        with conn:
            conn.execute("""
                CREATE TABLE IF NOT EXISTS nodes (
                    uid INTEGER PRIMARY KEY
                        CHECK(uid BETWEEN 1 AND 254),
                    name TEXT NOT NULL
                )
            """)

            columns = conn.execute(
                "PRAGMA table_info(nodes)"
            ).fetchall()

            uid_type = next(
                (row[2].upper() for row in columns
                 if row[1] == "uid"),
                None
            )

            # Migrate the original TEXT UID schema.
            if uid_type != "INTEGER":
                old_nodes = conn.execute(
                    "SELECT uid, name FROM nodes"
                ).fetchall()

                converted = [
                    (convert_legacy_uid(uid), name)
                    for uid, name in old_nodes
                ]

                ids = [uid for uid, _ in converted]

                if len(set(ids)) != len(ids):
                    raise ValueError(
                        "Multiple old UIDs map to the "
                        "same numeric node ID."
                    )

                conn.execute("""
                    CREATE TABLE nodes_new (
                        uid INTEGER PRIMARY KEY
                            CHECK(uid BETWEEN 1 AND 254),
                        name TEXT NOT NULL
                    )
                """)

                conn.executemany(
                    "INSERT INTO nodes_new (uid, name) "
                    "VALUES (?, ?)",
                    converted
                )

                conn.execute("DROP TABLE nodes")

                conn.execute(
                    "ALTER TABLE nodes_new RENAME TO nodes"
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


def get_latest_reading(conn, uid):
    return conn.execute("""
        SELECT timestamp, sensor_values, rssi, sequence
        FROM sensor_readings
        WHERE uid = ?
        ORDER BY id DESC
        LIMIT 1
    """, (uid,)).fetchone()


def format_sensor(value, index, decimal_places):
    places = decimal_places[index] if index < len(decimal_places) else 0
    return f"{Decimal(value).scaleb(-places):.{places}f}"


def load_nodes():
    nodes = {}
    now = datetime.now(timezone.utc)

    with closing(db_connect()) as conn:
        registered = conn.execute("""
            SELECT nodes.uid, name, decimal_places
            FROM nodes LEFT JOIN node_sensor_config USING (uid)
            ORDER BY name COLLATE NOCASE
        """).fetchall()

        for uid, name, decimal_config in registered:
            reading = get_latest_reading(conn, uid)
            decimal_places = sensors.load_decimal_places(decimal_config)

            node = {
                "name": name,
                "status": "Awaiting data",
                "last_seen": "Never",
                "sensors": {},
                "decimal_places": decimal_places,
            }

            if reading:
                timestamp, sensor_json, rssi, sequence = reading

                received_at = datetime.fromisoformat(
                    timestamp
                )

                age = max(
                    0,
                    (now - received_at).total_seconds()
                )

                node["status"] = (
                    "Online"
                    if age < OFFLINE_TIMEOUT
                    else "Offline"
                )

                if age < 60:
                    node["last_seen"] = (
                        f"{int(age)} sec ago"
                    )
                elif age < 3600:
                    node["last_seen"] = (
                        f"{int(age // 60)} min ago"
                    )
                else:
                    node["last_seen"] = (
                        f"{int(age // 3600)} hr ago"
                    )

                if sequence == SAMPLE_SEQUENCE:
                    node["last_seen"] = "Never"
                    node["status"] = "Awaiting data"
                    node["has_sample_readings"] = True

                values = json.loads(sensor_json)

                node["sensors"] = {
                    f"Sensor {i + 1}": (format_sensor(value, i, decimal_places), "")
                    for i, value in enumerate(values)
                }

                if rssi is not None:
                    node["sensors"]["RSSI"] = (
                        rssi, "dBm"
                    )

            nodes[uid] = node

    return nodes


def add_node(uid, name, decimal_places):
    try:
        with closing(db_connect()) as conn:
            with conn:
                conn.execute("""
                    INSERT INTO nodes (uid, name)
                    VALUES (?, ?)
                """, (uid, name))
                sensors.save_configuration(conn, uid, decimal_places)

        return True

    except sqlite3.IntegrityError:
        return False


def update_node(uid, name, decimal_places):
    with closing(db_connect()) as conn, conn:
        result = conn.execute(
            "UPDATE nodes SET name = ? WHERE uid = ?",
            (name, uid)
        )
        if result.rowcount != 1:
            return False
        sensors.save_configuration(conn, uid, decimal_places)
        return True


def delete_node(uid):
    with closing(db_connect()) as conn:
        with conn:
            conn.execute("BEGIN IMMEDIATE")
            pending = conn.execute("""
                SELECT 1 FROM ota_transfers
                WHERE uid = ? AND status IN ('Queued', 'Transferring')
            """, (uid,)).fetchone()
            if pending:
                return False

            conn.execute(
                "DELETE FROM sensor_readings WHERE uid = ?",
                (uid,)
            )
            sensors.save_configuration(conn, uid, [])
            conn.execute(
                "DELETE FROM nodes WHERE uid = ?",
                (uid,)
            )
    return True


def get_node_history(uid, decimal_places, limit=50):
    with closing(db_connect()) as conn:
        rows = conn.execute("""
            SELECT timestamp, sensor_values, rssi
            FROM sensor_readings
            WHERE uid = ?
            ORDER BY id DESC
            LIMIT ?
        """, (uid, limit)).fetchall()

    history = []

    for timestamp, values, rssi in rows:
        record = {
            "Timestamp (UTC)": timestamp,
            "RSSI (dBm)": rssi,
        }

        for i, value in enumerate(json.loads(values)):
            record[f"Sensor {i + 1}"] = format_sensor(value, i, decimal_places)

        history.append(record)

    return history


def get_chart_sensor_count(uid):
    with closing(db_connect()) as conn:
        return conn.execute("""
            SELECT COALESCE(MAX(json_array_length(sensor_values)), 0)
            FROM sensor_readings WHERE uid = ?
        """, (uid,)).fetchone()[0]


def get_chart_readings(uid, sensor_index, since):
    with closing(db_connect()) as conn:
        return conn.execute("""
            SELECT timestamp, json_extract(sensor_values, ?)
            FROM sensor_readings
            WHERE uid = ?
                AND json_array_length(sensor_values) > ?
                AND (? IS NULL OR julianday(timestamp) >= julianday(?))
            ORDER BY julianday(timestamp), id
        """, (f"$[{sensor_index}]", uid, sensor_index, since, since)).fetchall()


# ==========================================
# STREAMLIT INITIALIZATION
# ==========================================

st.set_page_config(
    page_title="LoRa Monitor",
    page_icon="📡",
    layout="wide",
    initial_sidebar_state="expanded"
)

st.markdown("""
<style>
.block-container {
    padding-top: 4rem;
    padding-bottom: 3rem;
}
[data-testid="stNumberInputStepUp"],
[data-testid="stNumberInputStepDown"] {
    display: none;
}
[data-testid="stMetric"] {
    background: #f5f7fb;
    border: 1px solid #e8ebf2;
    padding: 1rem;
    border-radius: 0.75rem;
}
</style>
""", unsafe_allow_html=True)


try:
    initialize_database()
except (sqlite3.Error, ValueError) as e:
    st.error(f"Database initialization failed: {e}")
    st.stop()


# ==========================================
# NAVIGATION
# ==========================================

def navigate_to(page):
    # Buttons inside the live fragment must rerun the sidebar and page router.
    st.session_state["requested_page"] = page
    st.rerun()


# ==========================================
# NODE LIST
# ==========================================

def show_node_list(nodes):
    online_count = sum(
        n["status"] == "Online"
        for n in nodes.values()
    )

    offline_count = sum(
        n["status"] == "Offline"
        for n in nodes.values()
    )

    waiting_count = sum(
        n["status"] == "Awaiting data"
        for n in nodes.values()
    )

    title_col, manage_col = st.columns([5, 1])

    title_col.title("LoRa Monitor")

    if manage_col.button(
        "Manage nodes",
        use_container_width=True
    ):
        navigate_to("Manage nodes")

    st.caption(
        "Gateway dashboard · Raspberry Pi 5"
    )

    metrics = st.columns(4)

    metrics[0].metric(
        "Registered nodes", len(nodes)
    )

    metrics[1].metric(
        "Online", online_count
    )

    metrics[2].metric(
        "Offline", offline_count
    )

    metrics[3].metric(
        "Awaiting data", waiting_count
    )

    st.subheader("Nodes")

    if not nodes:
        st.info(
            "No nodes registered. Add a node to begin."
        )
        return

    columns = st.columns(3)

    for index, (uid, node) in enumerate(nodes.items()):

        with columns[index % 3]:
            with st.container(border=True):

                st.markdown(
                    f"#### {node['name']}"
                )

                st.caption(f"Node ID: {uid}")

                st.write(
                    f"**{node['status']}** · "
                    f"Last seen {node['last_seen']}"
                )

                if st.button(
                    "View sensors",
                    key=f"view-{uid}",
                    use_container_width=True
                ):
                    st.session_state["selected_node"] = uid
                    st.rerun()


# ==========================================
# NODE DETAILS
# ==========================================

def show_sensor_chart(uid, decimal_places):
    st.subheader("Sensor chart")
    count = max(len(decimal_places), get_chart_sensor_count(uid))
    if not count:
        st.info("No sensor readings to plot yet.")
        return

    spans = {
        "Last hour": timedelta(hours=1),
        "Last 24 hours": timedelta(days=1),
        "Last 7 days": timedelta(days=7),
        "All time": None,
    }
    sensor_col, time_col = st.columns(2)
    sensor_index = sensor_col.selectbox(
        "Sensor number",
        range(count),
        format_func=lambda index: f"Sensor {index + 1}",
        key=f"chart_sensor_{uid}",
    )
    span = time_col.selectbox("Time span", list(spans), index=1, key=f"chart_span_{uid}")
    duration = spans[span]
    since = (datetime.now(timezone.utc) - duration).isoformat() if duration is not None else None
    rows = get_chart_readings(uid, sensor_index, since)
    if not rows:
        st.info("No readings for this sensor in the selected time span.")
        return

    chart_data = pd.DataFrame(
        [(datetime.fromisoformat(timestamp), float(format_sensor(value, sensor_index, decimal_places)))
         for timestamp, value in rows],
        columns=["timestamp", "reading"],
    )
    places = decimal_places[sensor_index] if sensor_index < len(decimal_places) else 0
    chart = alt.Chart(chart_data).mark_line(point=True).encode(
        x=alt.X("timestamp:T", title="Time (UTC)", scale=alt.Scale(type="utc")),
        y=alt.Y("reading:Q", title=f"Sensor {sensor_index + 1}", scale=alt.Scale(zero=False)),
        tooltip=[
            alt.Tooltip("utcyearmonthdatehoursminutesseconds(timestamp):T", title="Time (UTC)"),
            alt.Tooltip("reading:Q", title="Reading", format=f".{places}f"),
        ],
    )
    st.altair_chart(chart, use_container_width=True)


def show_node_detail(uid, node):
    if st.button("← All nodes"):
        st.session_state.pop(
            "selected_node", None
        )
        st.rerun()

    st.title(node["name"])

    st.caption(
        f"Node {uid} · {node['status']} · "
        f"Last seen {node['last_seen']}"
    )

    if node.get("has_sample_readings"):
        st.subheader("Sample sensor readings")
    else:
        st.subheader("Live sensor readings")

    if node["sensors"]:
        sensors = list(node["sensors"].items())

        sensor_columns = st.columns(
            min(3, len(sensors))
        )

        for index, (sensor_name, data) in enumerate(sensors):
            value, unit = data

            with sensor_columns[index % len(sensor_columns)]:
                st.metric(
                    sensor_name,
                    f"{value} {unit}".strip()
                )
    else:
        st.info(
            "No sensor readings received yet."
        )

    st.divider()

    show_sensor_chart(uid, node["decimal_places"])

    st.subheader("Reading history")

    history = get_node_history(uid, node["decimal_places"])

    if history:
        st.dataframe(
            history,
            use_container_width=True,
            hide_index=True
        )
    else:
        st.info("No historical readings available.")


# ==========================================
# NODE MANAGEMENT
# ==========================================

def sensor_count_input(key, count):
    return st.number_input(
        "Expected sensor count",
        min_value=0,
        max_value=sensors.MAX_SENSORS,
        value=count,
        key=f"{key}_count",
        help="Use 0 to detect the count from each payload and display whole numbers.",
    )


def sensor_decimal_inputs(key, count, current_places):
    if count:
        st.caption("Decimal places per sensor. For example, 2 displays 2534 as 25.34.")
    return [
        st.number_input(
            f"Sensor {index + 1} decimal places",
            min_value=0,
            max_value=sensors.MAX_DECIMAL_PLACES,
            value=current_places[index] if index < len(current_places) else 0,
            key=f"{key}_decimals_{index}",
        )
        for index in range(count)
    ]


def show_manage_nodes(nodes):
    title_col, back_col = st.columns([5, 1])

    title_col.title("Manage nodes")

    if back_col.button(
        "← Dashboard",
        use_container_width=True
    ):
        navigate_to("Nodes")

    st.caption(
        "Register, rename, or delete LoRa sensor nodes."
    )

    add_tab, edit_tab, delete_tab = st.tabs([
        "Add node", "Edit node", "Delete node"
    ])

    if updated := st.session_state.pop("updated_node", None):
        st.success(f"Node {updated} updated.")

    with add_tab:
        if st.session_state.pop("clear_add_node_fields", False):
            st.session_state.pop("add_node_id", None)
            st.session_state.pop("add_node_name", None)
            for index in range(st.session_state.get("add_count", 0)):
                st.session_state.pop(f"add_decimals_{index}", None)

        with st.container(border=True):
            uid = st.number_input(
                "Node ID (8-bit)",
                min_value=1,
                max_value=254,
                value=1,
                step=1,
                key="add_node_id",
            )

            name = st.text_input(
                "Node name",
                placeholder="For example: Berlin",
                key="add_node_name",
            )

            count = sensor_count_input("add", 0)
            decimal_places = sensor_decimal_inputs("add", count, [])
            submitted = st.button("Add node")

        if submitted:
            name = name.strip()

            if not name:
                st.error("Enter a node name.")

            elif add_node(uid, name, decimal_places):
                st.session_state["clear_add_node_fields"] = True
                st.success(
                    f"Node {name} ({uid}) registered."
                )
                st.rerun()

            else:
                st.error(
                    f"Node ID {uid} already exists."
                )

    with edit_tab:
        if not nodes:
            st.info("No registered nodes.")
        else:
            edit_uid = st.selectbox(
                "Select node to edit",
                options=list(nodes),
                format_func=lambda value: f"{nodes[value]['name']} (ID {value})",
            )
            current_name = nodes[edit_uid]["name"]
            current_places = nodes[edit_uid]["decimal_places"]
            with st.container(border=True):
                st.caption(f"Node ID: {edit_uid}")
                updated_name = st.text_input(
                    "Node name",
                    value=current_name,
                    key=f"edit_name_{edit_uid}",
                )
                count = sensor_count_input(f"edit_{edit_uid}", len(current_places))
                decimal_places = sensor_decimal_inputs(f"edit_{edit_uid}", count, current_places)
                save_changes = st.button("Save changes")

            if save_changes:
                updated_name = updated_name.strip()
                if not updated_name:
                    st.error("Enter a node name.")
                elif update_node(edit_uid, updated_name, decimal_places):
                    st.session_state["updated_node"] = edit_uid
                    st.rerun()
                else:
                    st.error("This node is no longer registered.")

    with delete_tab:
        if not nodes:
            st.info("No registered nodes.")
        else:
            uid = st.selectbox(
                "Select node",
                options=list(nodes),
                format_func=lambda value: (
                    f"{nodes[value]['name']} "
                    f"(ID {value})"
                )
            )

            confirmed = st.checkbox(
                "Delete this node and its stored readings",
                key=f"confirm_{uid}"
            )

            if st.button(
                "Delete node",
                disabled=not confirmed
            ):
                if not delete_node(uid):
                    st.error("This node has a queued or active OTA transfer.")
                    return

                if st.session_state.get(
                    "selected_node"
                ) == uid:
                    st.session_state.pop(
                        "selected_node", None
                    )

                st.success("Node deleted.")
                st.rerun()


# ==========================================
# OTA PAGE
# ==========================================

@st.fragment(run_every="2s")
def show_ota_progress():
    with closing(db_connect()) as conn:
        transfers = conn.execute("""
            SELECT id, uid, filename, size, status, bytes_sent, message
            FROM ota_transfers ORDER BY id DESC LIMIT 10
        """).fetchall()
    if transfers:
        st.subheader("Recent transfers")
    for transfer_id, uid, name, size, status, sent, message in transfers:
        st.progress(sent / size, text=f"#{transfer_id} · Node {uid} · {status} ({sent:,}/{size:,} bytes)")
        st.caption(name)
        if message:
            st.caption(message)


def show_ota_page(nodes):
    st.title("OTA firmware transfer")

    st.caption(
        "Select an STM32 firmware binary (up to 384 KiB) and target node."
    )

    ota_nodes = [uid for uid in ota.OTA_NODE_IDS if uid in nodes]
    if not ota_nodes:
        st.info("Register node ID 1 or 2 to start an STM32 OTA transfer.")
        show_ota_progress()
        return

    uid = st.selectbox(
        "Target node",
        options=ota_nodes,
        format_func=lambda value: (
            f"{nodes[value]['name']} "
            f"(ID {value})"
        )
    )

    firmware = st.file_uploader(
        "Firmware binary",
        type=["bin"]
    )

    if firmware is not None:
        st.write(
            f"**File:** {firmware.name}"
        )

        st.write(
            f"**Size:** {firmware.size:,} bytes"
        )

    if st.button(
        "Start OTA transfer",
        disabled=firmware is None,
        use_container_width=True
    ):
        try:
            with closing(db_connect()) as conn, conn:
                queued = ota.enqueue(conn, uid, firmware.name, firmware.getvalue())
        except (sqlite3.Error, ValueError) as error:
            st.error(f"Could not queue firmware: {error}")
        else:
            if queued:
                st.success("Firmware queued for the gateway.")
            else:
                st.warning("The node is unavailable or already has a pending transfer.")

    show_ota_progress()


# ==========================================
# LIVE DASHBOARD
# ==========================================

@st.fragment(run_every="5s")
def show_live_dashboard():
    nodes = load_nodes()

    selected = st.session_state.get(
        "selected_node"
    )

    if selected in nodes:
        show_node_detail(
            selected,
            nodes[selected]
        )
    else:
        show_node_list(nodes)


# ==========================================
# SIDEBAR
# ==========================================

with st.sidebar:
    st.title("📡 LoRa Monitor")

    page_options = [
        "Nodes",
        "Manage nodes",
        "OTA transfer"
    ]

    requested_page = st.session_state.pop("requested_page", None)
    if requested_page in page_options:
        st.session_state["page"] = requested_page
    elif st.session_state.get("page") not in page_options:
        st.session_state["page"] = "Nodes"

    page = st.radio(
        "Dashboard",
        page_options,
        key="page",
        label_visibility="collapsed"
    )

    st.divider()

    st.caption("Database: Connected")
    st.caption("Live refresh: 5 seconds")


# ==========================================
# PAGE ROUTING
# ==========================================

if page == "Nodes":
    show_live_dashboard()

elif page == "Manage nodes":
    show_manage_nodes(load_nodes())

elif page == "OTA transfer":
    show_ota_page(load_nodes())
