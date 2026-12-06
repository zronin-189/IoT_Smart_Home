#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

host=$(awk '/^listener / {print $3}' mqtt/mosquitto.conf)
topic=home/SW01/telemetry
payload=SMART_HOME_PHASE1
mosquitto -c mqtt/mosquitto.conf > mqtt/broker-smoke.log 2>&1 &
broker=$!
trap 'kill "$broker" 2>/dev/null || true' EXIT
sleep 1
kill -0 "$broker"

mosquitto_sub -h "$host" -u gateway -P "$(cat mqtt/gateway.password)" \
    -t "$topic" -C 1 -W 7 > mqtt/probe-result &
subscriber=$!
sleep 1
mosquitto_pub -h "$host" -u esp -P "$(cat mqtt/esp.password)" \
    -t "$topic" -q 1 -m "$payload"
wait "$subscriber"
grep -qx "$payload" mqtt/probe-result
echo MQTT_ROUNDTRIP_PASS

response=$(mosquitto_pub -V mqttv5 -h "$host" -t "$topic" -m denied 2>&1 || true)
echo "$response" | grep -qi 'authoriz'
echo MQTT_ANONYMOUS_DENIED

response=$(mosquitto_pub -V mqttv5 -h "$host" -u esp -P "$(cat mqtt/esp.password)" \
    -t home/SW02/telemetry -q 1 -m denied 2>&1 || true)
echo "$response" | grep -qi 'authoriz'
echo MQTT_ACL_DENIED
