const fs = require('node:fs');
const path = require('node:path');

const TOKEN_FILE = path.join(__dirname, 'mqtt', 'thingsboard.token');
const RPC_TOPIC = 'v1/gateway/rpc';
const { DEVICE } = require('./switch-control');

function createAdapter(token, status, connect, command) {
    const client = connect('mqtts://mqtt.eu.thingsboard.cloud:8883', {
        username: token,
        rejectUnauthorized: true,
        clean: true,
        queueQoSZero: false,
        reconnectPeriod: 5000,
        connectTimeout: 10000,
    });
    const devices = new Map();
    const requests = new Map();
    let reportedState;
    let lastPublishedState;
    client.on('connect', () => {
        client.subscribe(RPC_TOPIC, { qos: 1 }, (error, granted) => {
            status(error || !granted?.length || granted[0].qos > 1 ? 'RPC subscription failed' : 'online');
        });
    });
    client.on('close', () => {
        devices.clear();
        requests.clear();
        lastPublishedState = undefined;
        status('offline');
    });
    client.on('error', () => status('connection error'));
    client.on('message', (topic, payload, packet) => {
        if (topic !== RPC_TOPIC || payload.length > 1024 || packet?.retain) return;
        let request;
        try {
            request = JSON.parse(payload.toString());
        } catch {
            return;
        }
        const id = request?.data?.id;
        if (typeof request?.device !== 'string' || !Number.isSafeInteger(id)) return;
        const reply = data => {
            if (client.connected) {
                client.publish(RPC_TOPIC, JSON.stringify({ device: request.device, id, data }), { qos: 0 });
            }
        };
        if (request.device !== DEVICE || request.data.method !== 'setSwitch' ||
            typeof request.data.params !== 'boolean') {
            return reply({ success: false, error: 'invalid_command' });
        }
        const previous = requests.get(id);
        if (previous) {
            if (previous.result) reply(previous.result);
            return;
        }
        // shortcut: keep recent RPC results in RAM, use durable storage if cross-session deduplication is required.
        const entry = {};
        requests.set(id, entry);
        command(request.data.params, 'thingsboard_rpc', result => {
            if (requests.get(id) !== entry) return;
            entry.result = result;
            if (requests.size > 32) {
                for (const [key, value] of requests) {
                    if (value.result) {
                        requests.delete(key);
                        break;
                    }
                }
            }
            reply(result);
        });
    });

    function publish(id, sample) {
        client.publish('v1/gateway/telemetry', JSON.stringify({ [id]: [sample] }), { qos: 0 });
    }

    function publishReportedState() {
        if (!client.connected || !devices.get(DEVICE)?.ready || reportedState === undefined ||
            reportedState === lastPublishedState) return;
        lastPublishedState = reportedState;
        publish(DEVICE, { ts: Date.now(), values: { switch_state: reportedState } });
    }

    return {
        report(value) {
            reportedState = value;
            if (value === undefined) lastPublishedState = undefined;
            publishReportedState();
        },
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
                    if (deviceId === DEVICE) publishReportedState();
                });
        },
        close() {
            devices.clear();
            requests.clear();
            client.end(true);
        },
    };
}

function start(status, command) {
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
    return createAdapter(token, status, require('mqtt').connect, command);
}

module.exports = { start, createAdapter };
