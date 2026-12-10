# Python dashboard skeleton

This dashboard uses Streamlit and includes:

- A node dashboard with a **Manage nodes** button at the top.
- A Manage nodes page to register a node by device UID and name or delete a
  registered node.
- A node detail view with sample sensor readings.
- An OTA page whose target-node list includes registered nodes, with binary-file
  selection.

Node registrations are stored in `data/node_registry.sqlite3`, shared by the
dashboard and OTA page, and retained across app restarts. Deleting a node
removes it from both lists. Existing example-node readings are placeholders;
newly registered nodes show "Awaiting data" until gateway integration is
implemented. No gateway, SPI, LoRa, binary staging, chunking, or OTA transfer
is implemented. Selecting a file does not send or save it.

## Run locally

From the `dashboard` directory, create and activate a virtual environment, then
install the dashboard dependency:

### Linux/macOS

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
streamlit run app.py
```

### Windows PowerShell

```powershell
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -r requirements.txt
streamlit run app.py
```

The terminal prints the local URL to open in a browser. Replace the sample data
in `app.py` with gateway-provided node and sensor data when the gateway
interface is defined.
