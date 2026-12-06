#!/bin/sh
set -eu
umask 077
cd "$(dirname "$0")/.."

lan_ip=${1:?Usage: sh scripts/configure-mqtt.sh LAN_IP}
node -e 'if (!require("node:net").isIPv4(process.argv[1])) process.exit(1)' "$lan_ip"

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
sed -e "s|@LAN_IP@|$lan_ip|g" -e "s|@MQTT_DIR@|$mqtt_dir|g" mosquitto.conf.example > "$mqtt_dir/mosquitto.conf"
