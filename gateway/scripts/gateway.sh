#!/bin/sh
set -eu
umask 077
cd "$(dirname "$0")/.."

running() {
    [ -s "mqtt/$1.pid" ] || return 1
    pid=$(cat "mqtt/$1.pid")
    case $pid in ''|*[!0-9]*) return 1 ;; esac
    kill -0 "$pid" 2>/dev/null || return 1
    [ "$(readlink "/proc/$pid/cwd")" = "$PWD" ] || return 1
    case $(tr '\000' ' ' < "/proc/$pid/cmdline") in
        *"$2"*) return 0 ;;
    esac
    return 1
}

broker_pattern='mosquitto -c mqtt/mosquitto.conf'
red_pattern='node-red'
case ${1:-} in
    start)
        test -s mqtt/mosquitto.conf
        network_interface=$(awk '$1 == "bind_interface" { print $2; exit }' mqtt/mosquitto.conf)
        test -n "$network_interface"
        export GATEWAY_LAN_IP=$(ip -4 -o addr show dev "$network_interface" scope global | awk 'NR == 1 { split($4, address, "/"); print address[1] }')
        test -n "$GATEWAY_LAN_IP"
        export GATEWAY_MQTT_PASSWORD=$(cat mqtt/gateway.password)
        node - <<'JS'
const fs = require('node:fs');
const crypto = require('node:crypto');
const bcrypt = require('bcryptjs');
if (!fs.existsSync('mqtt/editor.password')) {
    fs.writeFileSync('mqtt/editor.password', crypto.randomBytes(18).toString('hex') + '\n', { mode: 0o600 });
}
if (!fs.existsSync('mqtt/editor.json')) {
    const password = fs.readFileSync('mqtt/editor.password', 'utf8').trim();
    const data = {hash: bcrypt.hashSync(password, 10), credentialSecret: crypto.randomBytes(32).toString('hex')};
    fs.writeFileSync('mqtt/editor.json', JSON.stringify(data), { mode: 0o600 });
}
if (!fs.existsSync('flows_cred.json')) {
    const credentials = {'lan-broker': {user:'gateway', password:'${GATEWAY_MQTT_PASSWORD}'}};
    fs.writeFileSync('flows_cred.json', JSON.stringify(credentials), { mode: 0o600 });
}
JS
        if ! running broker "$broker_pattern"; then
            nohup mosquitto -c mqtt/mosquitto.conf < /dev/null > mqtt/broker.log 2>&1 &
            echo "$!" > mqtt/broker.pid
        fi
        if ! running red "$red_pattern"; then
            TZ=Asia/Ho_Chi_Minh nohup node node_modules/node-red/red.js --userDir "$PWD" --settings "$PWD/settings.js.example" < /dev/null > mqtt/node-red.log 2>&1 &
            echo "$!" > mqtt/red.pid
        fi
        sleep 3
        running broker "$broker_pattern" && running red "$red_pattern"
        ;;
    stop)
        if running red "$red_pattern"; then kill "$pid"; fi
        if running broker "$broker_pattern"; then kill "$pid"; fi
        ;;
    status)
        if running broker "$broker_pattern"; then echo 'Mosquitto running'; else echo 'Mosquitto stopped'; fi
        if running red "$red_pattern"; then echo 'Node-RED running'; else echo 'Node-RED stopped'; fi
        ;;
    *) echo 'Usage: sh scripts/gateway.sh start|stop|status' >&2; exit 2 ;;
esac
