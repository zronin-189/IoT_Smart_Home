#!/bin/sh
set -eu

interface=${1:-wlp4s0}
s3_ip=${2:-}
if [ "$#" -gt 2 ]; then
    echo "Usage: sh $0 [WIFI_INTERFACE] [S3_LAN_IPV4]" >&2
    exit 2
fi

addresses=$(ip -o -4 addr show dev "$interface" scope global)
ip_address=$(printf '%s\n' "$addresses" | awk 'NR == 1 {split($4, address, "/"); print address[1]}')
if [ -z "$ip_address" ]; then
    echo "No IPv4 address on $interface." >&2
    exit 1
fi
printf 'Wi-Fi interface: %s, IPv4: %s\n' "$interface" "$ip_address"

listeners=$(ss -H -ltn '( sport = :1883 )')
printf 'Mosquitto: %s\n' "$(systemctl is-active mosquitto || true)"
result=0
if printf '%s\n' "$listeners" | awk -v address="$ip_address:1883" '$4 == address {found=1} END {exit !found}'; then
    printf 'MQTT listener matches Wi-Fi: %s:1883\n' "$ip_address"
else
    printf 'No MQTT listener at %s:1883. If Mosquitto is bound to this Wi-Fi interface, restart it and rerun this check.\n' "$ip_address"
    result=1
fi

echo 'Established MQTT sessions:'
ss -H -tn state established '( sport = :1883 )'
if curl -fsS --max-time 4 -o /dev/null http://127.0.0.1:1880/dashboard/devices; then
    echo 'Node-RED dashboard responds on localhost.'
else
    echo 'Node-RED dashboard did not respond on localhost.'
    result=1
fi

if [ -n "$s3_ip" ]; then
    if ! curl -fsS --max-time 4 "http://$s3_ip/api/status" | python3 -c '
import json, sys
data = json.load(sys.stdin)
print("S3:", {key: data.get(key) for key in
              ("mode", "wifi_connected", "mqtt_connected", "gateway_ready")})
print("ESP-NOW:", [(node["name"], node["ago"]) for node in data.get("nodes", [])])
if not data.get("gateway_ready"):
    print("S3 has no cloud_ready=True heartbeat from the gateway.")
    sys.exit(1)
'; then
        result=1
    fi
fi
exit "$result"
