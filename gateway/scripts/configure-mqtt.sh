#!/bin/sh
set -eu
umask 077
cd "$(dirname "$0")/.."

network_interface=${1:-$(ip -4 route show default | awk 'NR == 1 { print $5; exit }')}
if [ -z "$network_interface" ] || ! ip link show dev "$network_interface" >/dev/null 2>&1; then
    echo "Usage: sh scripts/configure-mqtt.sh [NETWORK_INTERFACE]" >&2
    exit 2
fi

mqtt_dir=$PWD/mqtt
mkdir -p "$mqtt_dir"
chmod 700 "$mqtt_dir"
for account in esp gateway simulator; do
    if [ ! -s "$mqtt_dir/$account.password" ]; then
        node -p 'require("node:crypto").randomBytes(24).toString("hex")' > "$mqtt_dir/$account.password"
    fi
done

mosquitto_passwd -b -c "$mqtt_dir/passwords.new" esp "$(cat "$mqtt_dir/esp.password")"
mosquitto_passwd -b "$mqtt_dir/passwords.new" gateway "$(cat "$mqtt_dir/gateway.password")"
mosquitto_passwd -b "$mqtt_dir/passwords.new" simulator "$(cat "$mqtt_dir/simulator.password")"
mv "$mqtt_dir/passwords.new" "$mqtt_dir/passwords"
cp mosquitto.acl "$mqtt_dir/acl"
sed -e "s|@LAN_INTERFACE@|$network_interface|g" -e "s|@MQTT_DIR@|$mqtt_dir|g" mosquitto.conf.example > "$mqtt_dir/mosquitto.conf"
