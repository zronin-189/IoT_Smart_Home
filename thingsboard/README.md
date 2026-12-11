# ThingsBoard dashboard export

The exported `SW01` dashboard configuration is archived here as `SW01-dashboard.json`.

To refresh the backup in ThingsBoard Cloud EU, open the `SW01` dashboard, choose **Export JSON configuration**, keep **Embed dashboard images and resources** enabled, and click **Export**. If the browser downloads the file elsewhere, move or copy it into this directory. Do not export or commit access tokens, passwords, or other credentials.

## Restore the Smart Home dashboards

- ThingsBoard Cloud: use **Dashboards → Import dashboard** and select `SW01-dashboard.json`. Confirm that both RPC buttons per channel target the matching device (`SW01` for J3 and `SW02` for J4) and that each value card reads `switch_state` on that device. Rebind device references if the target tenant uses different entity IDs.
- Node-RED: use **Import** with `gateway/flows.live-export.json` on a fresh runtime or replace the matching SmartHome tabs to avoid duplicate controls. Install the project gateway dependencies and configure its settings before deploying. Set `GATEWAY_LAN_IP` and configure broker credentials separately. The export includes the running SmartHome flow and omits unrelated laptop tabs.
