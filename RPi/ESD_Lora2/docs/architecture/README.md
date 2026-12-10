# Raspberry Pi 5 LoRa Sensor Dashboard Architecture

## 1. Purpose

This project is a skeleton for a Raspberry Pi 5 gateway connected to an SPI LoRa
module. The gateway communicates with remote sensor nodes, while a dashboard
shows available nodes and their sensor readings. The dashboard also provides an
OTA workflow for selecting a binary file and sending it to a node over LoRa.

This document describes intended components and data flows. It does not specify
an implementation, protocol, LoRa module model, or sensor hardware.

## 2. System overview

```text
┌─────────────────────┐       SPI        ┌──────────────────────────────┐
│ LoRa radio module   │◄────────────────►│ Raspberry Pi 5 gateway       │
└──────────┬──────────┘                  │                              │
           │ LoRa                         │ Radio / SPI boundary         │
           ▼                              │ Node and sensor handling     │
┌─────────────────────┐                  │ OTA transfer coordination    │
│ Remote sensor nodes │                  └──────────────┬───────────────┘
└─────────────────────┘                                 │
                                                       │ local API / events
                                                       ▼
                                          ┌──────────────────────────────┐
                                          │ Dashboard                    │
                                          │ Node list → node sensors     │
                                          │ OTA binary selection/send    │
                                          └──────────────────────────────┘
```

The gateway is the bridge between the local dashboard and remote LoRa nodes.
The dashboard does not communicate with the radio module directly.

## 3. Main components

### Raspberry Pi 5 gateway

The gateway owns the hardware-facing and node-facing responsibilities:

- **SPI boundary** — interface between the Raspberry Pi 5 and the attached LoRa
  module. Pin assignments, bus settings, and electrical requirements depend on
  the selected module and must be documented before implementation.
- **LoRa boundary** — radio send/receive responsibilities and the boundary for
  any later-selected radio driver.
- **Node handling** — tracks discovered or configured nodes and associates
  received messages with a node.
- **Sensor handling** — accepts sensor readings and makes the latest values
  available to the dashboard.
- **OTA coordination** — accepts an OTA transfer request, divides the selected
  binary into transfer-sized chunks, sends those chunks to the intended node,
  and tracks transfer progress and completion.
- **Local interface** — exposes node, sensor, and OTA status to the dashboard.
  The specific API and transport are to be selected during implementation.

### Remote nodes

Each node is a LoRa endpoint with an identity and one or more sensors. A node
reports readings to the gateway and may receive an OTA binary transfer. Node
identity, addressing, sensor schemas, acknowledgements, retry rules, and
firmware-side update behavior remain to be defined.

### Dashboard

The initial Python dashboard skeleton is implemented with Streamlit in
`dashboard/app.py`. It currently uses sample node and sensor data and does not
connect to the gateway.

Nodes can be added or deleted from the Manage nodes page, accessible from the
top of the Nodes dashboard. The registry is stored in
`data/node_registry.sqlite3` and supplies both the node list and OTA target
selector. Newly registered nodes remain in an "Awaiting data" state until
gateway integration is added. Deletions persist and are not undone by
placeholder sample data.

The dashboard has three primary user-facing views:

1. **Node list (first screen)** — shows available nodes and their current
   status.
2. **Node detail** — opened by selecting a node; shows that node's sensor
   values and relevant status.
3. **OTA transfer** — lets the user select a binary file from the local system,
   choose a target node, initiate transfer, and view progress or outcome.

The dashboard is responsible for presentation and user input. It does not
implement radio or SPI access. In the current skeleton, the OTA form accepts a
`.bin` file selection but does not save or transmit it.

## 4. Data flows

### Sensor readings

1. A remote node collects sensor data.
2. The node sends a reading over LoRa.
3. The LoRa module receives the transmission and communicates it to the gateway
   over SPI.
4. The gateway associates the reading with a node and sensor, then updates the
   data exposed to the dashboard.
5. The dashboard shows the node on the first screen and its readings after the
   user selects that node.

### OTA binary transfer

1. The user selects a binary file in the dashboard and chooses a target node.
2. The dashboard submits the transfer request to the gateway.
3. The gateway validates the request and stages the input binary under
   `data/ota/incoming/`.
4. The gateway divides the binary into chunks appropriate to the eventual
   protocol and radio payload limits. Chunk data and transfer metadata may be
   staged under `data/ota/chunks/` and `data/ota/manifests/`.
5. The gateway sends chunks through the SPI-connected LoRa module to the target
   node.
6. The gateway reports progress and the final outcome to the dashboard.
7. The node-side OTA process validates and applies the received firmware. Its
   bootloader and recovery behavior are outside this skeleton and must be
   designed for the selected node hardware.

Transfers should not be considered successful merely because the gateway sent
all chunks. Acknowledgement, integrity verification, and node-reported
completion need to be specified in the transfer protocol.

## 5. Repository layout

```text
dashboard/
  app.py                        Streamlit dashboard skeleton
  requirements.txt              Python dashboard dependencies
  README.md                     Dashboard setup instructions

gateway/
  config/                       Runtime configuration
  src/
    lora/                       Radio integration boundary
    nodes/                      Node identity and status
    ota/                        OTA staging and transfer coordination
    sensors/                    Sensor readings and presentation data
    spi/                         Raspberry Pi SPI integration boundary
  tests/                        Gateway tests

hardware/
  lora-module/                  Selected radio module references
  raspberry-pi-5/
    spi/                         Pi SPI wiring and setup references

shared/
  schemas/                      Shared node, sensor, and OTA data contracts

data/
  node_registry.sqlite3           Persistent registered node UIDs and names
  telemetry/                    Local telemetry data, if persistence is added
  ota/
    incoming/                    Selected source binaries staged for transfer
    chunks/                      Prepared transfer chunks
    manifests/                   Transfer metadata
  logs/                          Local application logs

docs/
  architecture/                  System architecture documentation
  hardware/                      Hardware and wiring documentation
  interfaces/                    Protocol and API documentation
```

The data directories are runtime storage locations, not source-code locations.
Binary files, generated chunks, logs, and telemetry should be excluded from
version control unless there is a specific reason to track an example fixture.

## 6. Boundaries and responsibilities

| Concern | Owner |
|---|---|
| SPI configuration and radio hardware access | Gateway SPI / LoRa boundary |
| Node addressing and received-message association | Gateway node handling |
| Sensor reading representation | Shared schemas and gateway sensor handling |
| Node list and selected-node navigation | Dashboard |
| Binary file selection and target-node selection | Dashboard |
| Binary staging, chunking, transmission, and progress | Gateway OTA coordination |
| Firmware validation and installation | Remote node firmware (not included) |

Keep dashboard UI components independent of hardware details. Keep radio and
SPI details behind gateway boundaries so the selected LoRa module or transport
can be integrated without spreading hardware-specific behavior through the
dashboard.

## 7. Decisions required before implementation

- Exact LoRa module, radio chipset, and supported driver.
- SPI bus, chip-select, interrupt/reset pins, voltage levels, and Pi 5 wiring.
- LoRa regional frequency plan, permitted transmit power, and airtime limits.
- Node identity/addressing and message format.
- Sensor identifiers, units, timestamps, and stale/offline behavior.
- Gateway-to-dashboard API and whether updates are polled or pushed.
- Maximum firmware size and radio payload/chunk sizing.
- OTA acknowledgement, retry, resume, integrity/hash, authentication, and
  version-compatibility rules.
- Node bootloader, rollback, and power-loss recovery behavior.
- Authentication and authorization for dashboard access and firmware uploads.
- Retention and cleanup policy for staged binaries, chunks, telemetry, and logs.

## 8. Suggested implementation order

1. Select the radio module and document the Pi 5 SPI wiring and constraints.
2. Define shared node, sensor, and OTA transfer schemas.
3. Establish gateway SPI/LoRa and dashboard communication boundaries.
4. Implement node discovery/status and sensor reporting.
5. Build the node-list and node-detail dashboard views.
6. Define and implement a reliable, integrity-checked OTA protocol on both
   gateway and node sides.
7. Add the dashboard binary-selection, target selection, progress, and outcome
   workflow.
8. Validate hardware behavior and transfer recovery before relying on OTA for
   field updates.
