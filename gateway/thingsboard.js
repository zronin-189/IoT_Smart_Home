const fs = require('node:fs');
const path = require('node:path');

const TOKEN_FILE = path.join(__dirname, 'mqtt', 'thingsboard.token');

function createAdapter(token, status, connect) {
    const client = connect('mqtts://mqtt.eu.thingsboard.cloud:8883', {
        username: token,
        rejectUnauthorized: true,
        clean: true,
        queueQoSZero: false,
        reconnectPeriod: 5000,
        connectTimeout: 10000,
    });
    const devices = new Map();
    client.on('connect', () => status('online'));
    client.on('close', () => {
        devices.clear();
        status('offline');
    });
    client.on('error', () => status('connection error'));

    function publish(id, sample) {
        client.publish('v1/gateway/telemetry', JSON.stringify({ [id]: [sample] }), { qos: 0 });
    }

    return {
        send({ deviceId, timestamp, payload }) {
            if (!client.connected) return;
            const sample = { ts: timestamp, values: payload };
            const entry = devices.get(deviceId);
            if (entry?.ready) {
                publish(deviceId, sample);
                return;
            }
            if (entry) {
                entry.sample = sample;
                return;
            }
            const pending = { ready: false, sample };
            devices.set(deviceId, pending);
            client.publish('v1/gateway/connect', JSON.stringify({ device: deviceId, type: 'smart_switch' }),
                { qos: 1 }, (error) => {
                    if (devices.get(deviceId) !== pending) return;
                    if (error || !client.connected) {
                        devices.delete(deviceId);
                        return;
                    }
                    pending.ready = true;
                    publish(deviceId, pending.sample);
                    delete pending.sample;
                });
        },
        close() {
            devices.clear();
            client.end(true);
        },
    };
}

function start(status) {
    let token;
    try {
        token = fs.readFileSync(TOKEN_FILE, 'utf8').trim();
    } catch (error) {
        status(error.code === 'ENOENT' ? 'token missing' : 'token unreadable');
        return;
    }
    if (!token) {
        status('token missing');
        return;
    }
    return createAdapter(token, status, require('mqtt').connect);
}

module.exports = { start, createAdapter };
