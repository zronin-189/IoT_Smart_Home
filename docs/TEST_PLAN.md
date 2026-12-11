# Smart Home IoT — Test Plan and Evidence

Last updated: 2026-12-07. The main roadmap is `SMART_HOME_IOT_IMPLEMENTATION_PLAN.md`, section 8. This file separates observed results from simulations and tests not run. Thresholds in the roadmap are targets, not guarantees.

## Verified environment

- `[verified: docs/PROGRESS.md and Termux runtime]` Android/Termux gateway; Node-RED 5.0.10, Node.js 24.22.3, Mosquitto 2.1.4, FlowFuse Dashboard 1.38.0.
- `[verified: live Dashboard]` SW01 reports firmware 1.3.0; ThingsBoard Cloud EU and MQTT LAN currently show connected.
- `[verified: user]` Current presentation endpoints are virtual/simulated. Do not present their results as physical relay measurements.
- `[verified: user]` Router WAN state cannot be confirmed; no router outage was attempted in this validation.

## Method and metrics

- For gateway-local latency, use the Node-RED `switch-control.js` elapsed time from command publish to matching ACK on the same gateway clock. Do not mix it with browser-to-cloud observation time.
- Include failed requests in success-rate denominators. A timeout is not evidence that a command was not applied.
- Calculate p95 only from the raw sample list. The historical Phase 3 notes preserve sample count, min, median and max, but not the full list; p95 is therefore `NOT COMPUTED`.
- Keep cloud-down mocks, simulated devices, live LAN UI, ThingsBoard Cloud and physical hardware as distinct evidence environments.

## Roadmap test matrix

| ID | Scenario | Result | Evidence / limitation |
|---|---|---|---|
| T01 | MQTT local publish/subscribe | PASS (historical) | Phase 1 `check-mqtt.sh` round-trip and ACL evidence is recorded in project progress. Script remains at `gateway/scripts/check-mqtt.sh`; do not run it against an already-running broker. |
| T02 | Continuous telemetry for at least 10 minutes | PASS (historical) | Phase 2B check records 140/140 samples matching seq 116–255 over 696 seconds. This is previous device/cloud evidence. |
| T03 | ThingsBoard telemetry | PASS (historical/live) | Phase 6.2 dashboard showed SW01 `switch_state` updates and history; the current live dashboard reports cloud connected. |
| T04 | Ten local control commands | PASS (historical) | Phase 3 check records 10/10 matching ACKs; gateway-to-ACK latency min 141 ms, median 412.5 ms, max 1557 ms. Raw values and p95 are unavailable here. |
| T05 | Ten remote ThingsBoard commands | PASS (historical) | Phase 3 check records 10 unique ACK IDs, 0 recorded failures; gateway-to-ACK min 103 ms, median 412 ms, max 1336 ms. Raw values and p95 are unavailable here. |
| T06 | Two dashboards control in sequence | PASS (historical) | Phase 3 record confirms local/ThingsBoard state synchronization and confirmed reported state; current remote API behavior is covered by Phase 4 checker. |
| T07 | Internet unavailable while LAN remains | PASS (simulation only) | Phase 6.6 integration checker keeps virtual LAN/device handlers available while cloud adapter is offline. Actual router WAN loss is unresolved. |
| T08 | Device Wi-Fi loss and reconnect | PASS (historical hardware) | Phase 2 deliberately disconnected ESP station Wi-Fi. Serial showed Wi-Fi and MQTT reconnecting, and Android received telemetry again. Phase 4 covers offline/stale in simulation. Current firmware was not retested on hardware. |
| T09 | Broker/Node-RED restart and recovery | PASS (historical + simulation) | User restarted Node-RED after Phase 6.3 and API/Dashboard returned 200; Phase 4 checker covers restart/reconnect behavior. |
| T10 | Invalid payload and duplicate command | PASS (simulation) | Phase 3 control test and Phase 4 checker cover schema rejection, duplicate/mismatched ACK and device isolation. |
| T11 | Device offline or ACK timeout | PASS (simulation + prior runtime) | Phase 3 records Dashboard timeout/offline behavior; current checkers cover timeout and ACK correlation. |
| T12 | Two Device IDs remain isolated | PASS (simulation + historical runtime) | Phase 4 checker verifies registry routing; prior phase record observed SW01 active while SW02 was offline. |
| T13 | OTA with no newer version | PASS (prior live UI) | Dashboard OTA check reported SW01 already current; no install or reboot was requested. |
| T14 | Valid OTA | PASS (historical) | Phase 5B.4/5B.5 records OTA version transitions and image verification. Treat as prior project evidence; not repeated here. |
| T15 | Wrong OTA hash/model or interrupted download | PASS (historical fault injection) | Phase 5B.4 records rejection of invalid model/hash and interrupted stream with prior boot metadata preserved. |
| T16 | OTA rollback/recovery | PASS (hardware pending-reset rollback + historical USB recovery) | `[verified: ESP32-S3, 2026-12-07]` With app0 sequence 5/VALID retained as fallback, app1 sequence 6 was set to `PENDING_VERIFY`; after reset, live otadata showed sequence 6 `ABORTED` and sequence 5 `VALID`, and UART showed app0 telemetry continuing (`mqtt_uptime_s`). This proves bootloader recovery when an app is still pending on a subsequent reset. Separate first-boot `verifyOta() == false` attempts became `VALID` instead; that exact rejection path remains unresolved. Phase 5B.5 also verified USB recovery historically. |
| T17 | Android screen-off operation | PASS (owner accepted; limited direct evidence) | The user accepts the 2026-12-07 run based on Android smart operation and successful telemetry while the screen was off. Direct timing evidence covers approximately the final 15 minutes only; a later ADB power-state query read `Display Power: state=ON`, so continuous screen-off for the full hour was not directly measured. |
| T18 | Continuous soak for at least one hour | PASS | `[verified: Termux, 2026-12-07]` Summary records 3,600,000 ms (14:01:53.953–15:01:54.401 local time), 1,772 SW01 telemetry messages, 0 sequence gaps (9299–11070), 0 malformed messages, 0 MQTT/subscribe errors, 120 HTTP checks and 0 HTTP failures. PID 29559 no longer exists. Devices were virtual; no commands were sent. |
| T19 | Local schedule and scene while cloud is offline | PASS (simulation) | `gateway/scripts/check-phase6-integration.cjs` verifies local command, actual schedule Function output and sequential scene with cloud status offline and LAN/devices simulated online. |
| T20 | Physical switch state integration | NOT APPLICABLE YET | Current presentation devices are virtual. Requires agreed real switch/firmware integration in Phase 8. |
| T21 | Gateway loss while switch remains independently usable | NOT APPLICABLE YET | No physical switch/firmware behavior is present to test; defer to Phase 8. |

## Current regression commands

Run from repository root:

```sh
node gateway/scripts/check-phase4.cjs
node gateway/scripts/check-phase6.cjs
node gateway/scripts/check-scene.cjs
node gateway/scripts/check-schedule.cjs
node gateway/scripts/check-event-log.cjs
node gateway/scripts/check-phase6-integration.cjs
node gateway/scripts/check-ota-control.cjs
```

Current Phase 7 results are recorded in `.agent/phase7-checks.md` and `docs/PROGRESS.md`. These commands execute local simulation/checker code; they do not substitute for an Android screen-off soak, WAN outage, or physical relay test.

## Rebuild and demo artifacts

- Node-RED flow export: `gateway/flows.json` (tracked in the repository).
- ThingsBoard dashboard export: `thingsboard/SW01-dashboard.json` (parsed successfully; dashboard name `SW01`).
- Termux gateway setup and demo instructions: `gateway/README.md` and [REBUILD_AND_DEMO.md](REBUILD_AND_DEMO.md).
- Keep MQTT passwords and the ThingsBoard access token in the local Termux configuration only; do not add them to the repository.

`env PLATFORMIO_CORE_DIR="$PWD/.agent/pio-core" pio run -j 6 -d firmware` completed successfully for all six PlatformIO environments on 2026-12-07. This compiled firmware only; it did not flash or execute firmware on a board.

The passive soak utility is `gateway/scripts/soak-local-mqtt.cjs`. It reads the gateway credential from Termux without printing it, subscribes as the LAN gateway user to telemetry, and polls the Node-RED flow API. It sends no command, does not modify router settings, and writes a summary JSON only after its duration ends.

## Known limits

- Android phone gateway is a single point of failure; Android background restrictions and power loss may stop the services.
- Cloud history is not buffered while ThingsBoard is unavailable.
- The editor/dashboard are LAN-only but currently have no login; do not expose port 1880 to the public Internet.
- The home router WAN outage, phone 4G hotspot fallback, and real relay behavior remain unverified. The owner accepts T17 based on successful telemetry during the observed screen-off portion and Android smart operation, but a continuous full-hour screen-off interval was not directly measured.
- The bootloader's pending-reset fallback is verified on hardware. The app-level `verifyOta() == false` first-boot rejection path is still unresolved; do not treat that specific path as verified.

## R0-IOT mock addendum — 2026-12-07

These results are additional to T01–T21. They validate only local software fixtures; none is evidence that four physical ESP32 boards, an ESP-NOW link, a live ThingsBoard tenant, or real channels have been commissioned.

| ID | Scenario | Result | Evidence / limitation |
|---|---|---|---|
| R-01 | Existing prototype regression | PASS (local simulation) | Phase 4/6/OTA/schedule/scene/event checkers remained green after the mock-only extension. No hardware/runtime deployment in this run. |
| R-25 | Four logical devices / three MQTT clients, mixed capabilities | PASS (MOCK) | `check-r0-iot-routing.cjs` asserts four identities, exactly three direct client IDs and one child relationship; fixtures include switch-only, sensor-only and mixed nodes. |
| R-26 | Multi-channel command and legacy v1 compatibility | PASS (MOCK) | `check-r0-iot-contract.cjs` verifies v1 command/telemetry and v1.1 channel command/ACK; unknown and missing channels reject. BENCH portion NOT_RUN. |
| R-27 | Child telemetry/state over physical parent link | NOT_RUN | No MCU-to-MCU link test; protocol and parent mapping are still unconfirmed by EMB. |
| R-28 | Local/cloud RPC to physical child | NOT_RUN | Only local mock mapping tested. |
| R-29 | Child link loss while parent stays online | PASS (MOCK) | Routing checker separates child-link fault; child becomes unreachable and no success ACK is synthesized. |
| R-30 | Parent MQTT loss/reboot with child retained-online state | PASS (MOCK) | Parent-down makes child unreachable; NODE01 and NODE03 remain online. Real reconnect/handshake not tested. |
| R-33 | Capability revision, malformed info, unknown node/channel and ACL | PASS (MOCK policy + live ACL smoke) | Contract/routing checkers reject unknown IDs/channels and unapproved capability changes; `check-r0-iot-routing.cjs` verifies mock topic permissions. `[verified: host, 2026-12-08]` Mosquitto on `192.168.1.216:1883`: authenticated ESP→gateway topic round-trip passed, anonymous connect was denied, and ESP publish to `home/SW02/telemetry` was denied. Remaining ACL combinations are not exhaustively checked. |
| R-34 | Hierarchical room/node/channel dashboard and partial failures | NOT_RUN | Home/Room/Node/Channel mock page and channel command were checked statically/in-process; stale/unknown dashboard states and scene partial failure across four nodes remain to test. |
| R-35 | Energy fixture and coverage | NOT_RUN | No energy-channel fixture/calculation added; real meter and energy scope are unknown. |
| R-36 | Plug/unplug presence, kind mismatch, dashboard slot retention and control lockout | PASS (MOCK) | `check-r0-iot-routing.cjs` verifies the NODE04/SW01 slot remains registered while unplugged, rejects commands when absent/unknown/mismatched, and accepts replug with the expected kind. `check-r0-iot-dashboard.cjs` verifies persistent rows, detected-kind/status labels and disabled controls. No firmware payload or physical detection was tested. |
