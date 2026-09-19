# Industrial Machine Monitoring — LoRa to FFT Pipeline

An end-to-end IoT pipeline that captures vibration and audio data from machines outside Wi-Fi
range, transports it over LoRa, computes Fast Fourier Transforms server-side, and renders the
resulting frequency spectrums in a web dashboard. Operators can also control the remote nodes
from the same interface. The whole stack lives in a single monorepo with containerized
infrastructure so any team member can bring the system up locally with one command.

## Architecture at a glance

```
Edge node (ESP32/C++) --LoRa--> Gateway (ESP32/C++) --MQTT--> Mosquitto
                                                                  |
                                                     subscribe    |    publish
                                                                  v
                                            Python worker (reassembly + FFT)
                                                                  |
                                                                 SQL
                                                                  v
                                                               MySQL
                                                                  ^
                                                                 SQL
                                                                  |
                                              Python API (REST + WebSocket)
                                                                  |
                                                                  v
                                                          React dashboard
```

Telemetry flows upward. Commands flow back down the same path in reverse.

## Components

### Edge hardware — ESP32 + LoRa + C++

Remote ESP32 nodes sample raw time-domain sensor data: vibration via an ADXL345 over I²C and
audio via an INMP441 over I²S. Because they operate outside Wi-Fi coverage, they hold no network
credentials and speak only LoRa.

A LoRa frame carries at most ~222 bytes, while a single 256-sample window of `int16` data is 512
bytes. Each sampling window is therefore **fragmented across multiple LoRa frames**, tagged with a
window ID and fragment index so the server can reassemble it. Sampling runs at 1 kHz with a
reporting interval of 30 seconds or more, which keeps the shared radio channel within its airtime
budget.

Nodes also hold a short receive window after each transmission so they can accept commands from
the gateway.

### Gateway — ESP32 + C++

A dedicated ESP32 bridges the two networks. It listens for LoRa frames from every edge node and
republishes their payloads to MQTT over the local Wi-Fi. It is bidirectional: it also subscribes
to the command topic and relays incoming commands back over LoRa, resolving node IDs to radio
addresses. It holds no application logic and no state beyond that mapping.

### Message broker — Mosquitto via Docker

A containerized Mosquitto broker handles ingestion. The publish/subscribe layer decouples the
hardware data stream from backend processing, so either side can restart without the other
noticing, and adding nodes requires no backend changes.

### Processing worker — Python

A continuously running Python worker is the system's brain. It subscribes to the telemetry topics,
reassembles fragmented windows by window ID, discarding incomplete ones after a timeout, then
applies a Hann window and `numpy.fft.rfft` to convert the time-domain array into a frequency
spectrum. Keeping the transform here rather than on the microcontrollers frees the nodes from
heavy floating-point math and lets the analysis change without reflashing hardware. Results are
written to MySQL via SQL inserts.

At 1 kHz sampling with 256-point windows, the usable band reaches 500 Hz with a resolution of
roughly 3.9 Hz — sufficient for rotational harmonics and imbalance.

### API service — Python

A separate Python process exposes the data to the front end over REST and WebSocket, and accepts
commands going the other way. It shares the MySQL database with the worker but runs independently,
so a blocking MQTT loop never stalls HTTP requests.

### Database — MySQL via Docker

A containerized MySQL instance stores reassembled windows, computed frequency bins, detected
peaks, node IDs, timestamps, and an audit log of every command issued.

### Frontend — React

A React application renders dynamic spectrum charts from data pulled over REST, with WebSocket
updates as new windows arrive. It also provides remote control of the field nodes. The front end
never talks to MQTT or MySQL directly — every interaction goes through the Python API.

### Remote node control

Operators can enable or disable sampling on a node, change its reporting interval, switch which
machine it monitors, and ping it to check link quality. A command travels from React to the Python
API, which validates it, records it as pending, and publishes it to MQTT. The gateway relays it
over LoRa, the node applies it and acknowledges on its next uplink, and the acknowledgement
propagates back to the dashboard.

Because nodes only listen during their receive window, commands take up to one reporting interval
to land. The UI reflects pending, confirmed, and failed states rather than assuming success.

**Scope boundary:** control applies only to the monitoring hardware. The system observes the
industrial machinery and never actuates it. Disabling a node places it in standby — it stops
sampling but keeps listening — rather than cutting power, since a powered-down node could never
be reached again over radio.

## Repository layout

```
/firmware/node        ESP32 edge node (C++)
/firmware/gateway     ESP32 gateway (C++)
/backend/worker       MQTT subscriber, reassembly, FFT
/backend/api          REST + WebSocket service
/frontend             React dashboard
/infra                docker-compose: Mosquitto, MySQL
/docs                 architecture, C4 diagrams, MQTT contracts
```

## Running locally

`docker compose up` in `/infra` brings up Mosquitto and MySQL. The worker and API run against
them, and the dashboard can be exercised without hardware by publishing recorded windows to the
telemetry topics.
