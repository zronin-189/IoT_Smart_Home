# Rebuild and demo guide

This repository contains the Node-RED flow and the ThingsBoard Cloud dashboard configuration for the virtual-device demo. Runtime credentials stay outside Git.

## Restore the Android gateway

1. Follow [`gateway/README.md`](../gateway/README.md) to install the pinned Node-RED runtime in Termux and configure Mosquitto for the phone's current LAN address.
2. In the Node-RED editor, use **Import** and select [`gateway/flows.json`](../gateway/flows.json), then deploy the flow.
3. Configure MQTT and the ThingsBoard access token locally in Termux as described in the gateway README. Never copy those credentials into the repository.
4. Open the local dashboard at `http://LAN_IP:1880/dashboard/` and confirm the Overview, Devices, OTA, and System pages load.

## Restore the ThingsBoard dashboard

1. Sign in to the ThingsBoard Cloud EU tenant and open **Monitor → Dashboards**.
2. Choose **+ Add dashboard → Import dashboard**.
3. Upload [`thingsboard/SW01-dashboard.json`](../thingsboard/SW01-dashboard.json) and import it.
4. Open the imported dashboard and check that the device alias resolves to `SW01` and that telemetry widgets show the expected keys. Dashboard JSON restores configuration; it does not include telemetry history.

## Demo sequence

1. Show the local System page and the ThingsBoard dashboard.
2. Confirm SW01 telemetry is arriving and that `switch_state` is the reported state.
3. Demonstrate one local and one ThingsBoard command, checking that the reported state follows the device response.
4. Explain that SW01/SW02 are virtual for this demo. Do not present the simulation as proof of a physical relay, real WAN outage, or gateway-independent switching.

The ThingsBoard export was captured from dashboard `SW01`; importing it into a different tenant may require reconnecting the device alias and checking widget permissions. The team uses the existing shared tenant. A fresh-tenant restore is outside the Phase 7 acceptance scope approved by the project owner.
