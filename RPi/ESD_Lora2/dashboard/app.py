from contextlib import closing
import sqlite3
from pathlib import Path

import streamlit as st


SAMPLE_NODES = {
    "NODE-001": {
        "name": "Berlin",
        "status": "Online",
        "last_seen": "Just now",
        "sensors": {
            "Temperature": ("24.6", "°C"),
            "Humidity": ("58", "%"),
            "Battery": ("3.9", "V"),
        },
    },
    "NODE-002": {
        "name": "warsaw",
        "status": "Online",
        "last_seen": "2 min ago",
        "sensors": {
            "Water level": ("72", "%"),
            "Temperature": ("19.2", "°C"),
            "Battery": ("3.7", "V"),
        },
    },
    "NODE-003": {
        "name": "Normandy",
        "status": "Offline",
        "last_seen": "18 min ago",
        "sensors": {
            "Temperature": ("—", "°C"),
            "Humidity": ("—", "%"),
            "Battery": ("—", "V"),
        },
    },
}
NODE_DATABASE = Path(__file__).resolve().parents[1] / "data" / "node_registry.sqlite3"


def load_nodes() -> dict[str, dict]:
    NODE_DATABASE.parent.mkdir(parents=True, exist_ok=True)
    with closing(sqlite3.connect(NODE_DATABASE)) as connection:
        with connection:
            connection.execute(
                """
                CREATE TABLE IF NOT EXISTS nodes (
                    uid TEXT PRIMARY KEY,
                    name TEXT NOT NULL
                )
                """
            )
            registered_nodes = connection.execute(
                "SELECT uid, name FROM nodes ORDER BY name COLLATE NOCASE"
            ).fetchall()

    nodes = {}
    for uid, name in registered_nodes:
        if uid in SAMPLE_NODES:
            nodes[uid] = {**SAMPLE_NODES[uid], "name": name}
        else:
            nodes[uid] = {
                "name": name,
                "status": "Awaiting data",
                "last_seen": "Never",
                "sensors": {},
            }
    return nodes


def add_node(uid: str, name: str) -> bool:
    NODE_DATABASE.parent.mkdir(parents=True, exist_ok=True)
    try:
        with closing(sqlite3.connect(NODE_DATABASE)) as connection:
            with connection:
                connection.execute(
                    "INSERT INTO nodes (uid, name) VALUES (?, ?)",
                    (uid, name),
                )
    except sqlite3.IntegrityError:
        return False
    return True


def delete_node(uid: str) -> None:
    with closing(sqlite3.connect(NODE_DATABASE)) as connection:
        with connection:
            connection.execute("DELETE FROM nodes WHERE uid = ?", (uid,))


def navigate_to(page: str) -> None:
    st.session_state["page"] = page


st.set_page_config(
    page_title="LoRa Monitor",
    page_icon="📡",
    layout="wide",
    initial_sidebar_state="expanded",
)

st.markdown(
    """
    <style>
    .block-container { padding-top: 2rem; padding-bottom: 3rem; }
    [data-testid="stMetric"] {
        background: #f5f7fb;
        border: 1px solid #e8ebf2;
        padding: 1rem;
        border-radius: 0.75rem;
    }
    </style>
    """,
    unsafe_allow_html=True,
)


def show_node_list(nodes: dict[str, dict]) -> None:
    online_count = sum(node["status"] == "Online" for node in nodes.values())
    offline_count = sum(node["status"] == "Offline" for node in nodes.values())
    waiting_count = sum(node["status"] == "Awaiting data" for node in nodes.values())
    title_column, manage_column = st.columns([5, 1])
    title_column.title("LoRa Monitor")
    manage_column.button(
        "Manage nodes",
        use_container_width=True,
        on_click=navigate_to,
        args=("Manage nodes",),
    )
    st.caption("Gateway dashboard · Raspberry Pi 5")

    metric_columns = st.columns(4)
    metric_columns[0].metric("Registered nodes", len(nodes))
    metric_columns[1].metric("Online", online_count)
    metric_columns[2].metric("Offline", offline_count)
    metric_columns[3].metric("Awaiting data", waiting_count)

    st.subheader("Nodes")
    st.caption("Select a node to view its sensor readings.")

    if nodes:
        node_columns = st.columns(3)
        for index, (node_id, node) in enumerate(nodes.items()):
            with node_columns[index % len(node_columns)]:
                with st.container(border=True):
                    st.markdown(f"#### {node['name']}")
                    st.caption(node_id)
                    st.write(f"**{node['status']}** · Last seen {node['last_seen']}")
                    if st.button(
                        "View sensors",
                        key=f"view-{node_id}",
                        use_container_width=True,
                    ):
                        st.session_state["selected_node"] = node_id
                        st.rerun()

    st.info("Sample readings are placeholders; new nodes will show live data after gateway integration.")


def show_manage_nodes(nodes: dict[str, dict]) -> None:
    title_column, back_column = st.columns([5, 1])
    title_column.title("Manage nodes")
    back_column.button(
        "← Dashboard",
        use_container_width=True,
        on_click=navigate_to,
        args=("Nodes",),
    )

    st.caption("Add devices by UID and name, or remove registered devices.")
    add_tab, delete_tab = st.tabs(["Add node", "Delete node"])

    with add_tab:
        with st.form("add_node_form", clear_on_submit=True):
            uid = st.text_input("Device UID", placeholder="For example: 00A1B2C3")
            name = st.text_input("Node name", placeholder="For example: North Field")
            submitted = st.form_submit_button("Add node")

        if submitted:
            uid = uid.strip()
            name = name.strip()
            if not uid or not name:
                st.error("Enter both a device UID and a node name.")
            elif add_node(uid, name):
                st.success(f"Node {name} ({uid}) added.")
                st.rerun()
            else:
                st.error(f"A node with UID {uid} is already registered.")

    with delete_tab:
        if not nodes:
            st.info("There are no registered nodes to delete.")
        else:
            node_id = st.selectbox(
                "Node to delete",
                options=list(nodes),
                format_func=lambda value: f"{nodes[value]['name']} ({value})",
            )
            confirmed = st.checkbox(
                "I understand this removes the node from the dashboard and OTA list.",
                key=f"confirm_delete_{node_id}",
            )
            if st.button(
                "Delete node",
                key=f"delete_node_{node_id}",
                disabled=not confirmed,
            ):
                delete_node(node_id)
                if st.session_state.get("selected_node") == node_id:
                    st.session_state.pop("selected_node", None)
                st.success(f"Node {nodes[node_id]['name']} ({node_id}) deleted.")
                st.rerun()


def show_node_detail(node_id: str, node: dict) -> None:
    if st.button("← All nodes"):
        st.session_state.pop("selected_node", None)
        st.rerun()

    st.title(node["name"])
    st.caption(f"{node_id} · {node['status']} · Last seen {node['last_seen']}")
    st.subheader("Sensors")

    if node["sensors"]:
        sensor_columns = st.columns(len(node["sensors"]))
        for index, (sensor_name, (value, unit)) in enumerate(node["sensors"].items()):
            sensor_columns[index].metric(sensor_name, f"{value} {unit}")
        st.info("Sensor values are placeholders. Live readings will appear when connected.")
    else:
        st.info("No sensor readings have been received for this node yet.")


def show_ota_page(nodes: dict[str, dict]) -> None:
    st.title("OTA firmware transfer")
    st.caption("Select a firmware binary and target node.")

    if not nodes:
        st.info("Register a node on the Nodes page before starting an OTA transfer.")
        return

    node_id = st.selectbox(
        "Target node",
        options=list(nodes),
        format_func=lambda value: f"{nodes[value]['name']} ({value})",
    )
    firmware = st.file_uploader(
        "Firmware binary",
        type=["bin"],
        help="Choose a .bin firmware file from this computer.",
    )

    if firmware is not None:
        st.markdown("#### Selected file")
        file_column, size_column = st.columns(2)
        file_column.write(f"**Name:** {firmware.name}")
        size_column.write(f"**Size:** {firmware.size:,} bytes")
        st.warning(
            "Transfer is not connected yet. The file is not sent or saved by this "
            "skeleton."
        )

    st.button(
        "Start OTA transfer",
        disabled=firmware is None,
        use_container_width=True,
        help="Gateway transfer integration is not implemented.",
    )
    st.caption(f"Selected target: {node_id}")


with st.sidebar:
    st.title("📡 LoRa Monitor")
    page_options = ["Nodes", "Manage nodes", "OTA transfer"]
    if st.session_state.get("page") not in page_options:
        st.session_state["page"] = "Nodes"
    page = st.radio(
        "Dashboard",
        page_options,
        key="page",
        label_visibility="collapsed",
    )
    st.divider()
    st.caption("Gateway: Not connected")
    st.caption("Local node registry · Gateway integration pending")

nodes = load_nodes()

if page == "OTA transfer":
    show_ota_page(nodes)
elif page == "Manage nodes":
    show_manage_nodes(nodes)
else:
    selected_node = st.session_state.get("selected_node")
    if selected_node in nodes:
        show_node_detail(selected_node, nodes[selected_node])
    else:
        show_node_list(nodes)
