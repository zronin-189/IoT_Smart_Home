const fs = require('node:fs');
const path = require('node:path');

const TOKEN_FILE = path.join(__dirname, 'mqtt', 'thingsboard.token');
const RPC_TOPIC = 'v1/gateway/rpc';
const OTA_DEMO_DEVICES = Object.freeze({
    INDOOR_S3: 'S3_indoor',
    INDOOR_ESP32: 'base_indoor',
    OUTDOOR_ESP32: 'base_outdoor',
});
const { DEVICE, devices: registry } = require('./switch-control');

function createAdapter(token, status, connect, command, startSw02Ota = null) {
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
    const online = new Set();
    const reportedState = new Map();
    const lastPublishedState = new Map();
    client.on('connect', () => {
        for (const id of online) announce(id);
        client.subscribe(RPC_TOPIC, { qos: 1 }, (error, granted) => {
            status(error || !granted?.length || granted[0].qos > 1 ? 'RPC subscription failed' : 'online');
        });
    });
    client.on('close', () => {
        devices.clear();
        requests.clear();
        lastPublishedState.clear();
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
        if (request.device === 'SW02' && request.data.method === 'startSw02Ota' &&
            request.data.params === true && startSw02Ota) {
            const key = JSON.stringify([request.device, id]);
            let entry = requests.get(key);
            if (!entry) {
                entry = { result: startSw02Ota(values => publish('SW02', { ts: Date.now(), values })) };
                requests.set(key, entry);
                if (requests.size > 32) requests.delete(requests.keys().next().value);
            }
            return reply(entry.result);
        }
        if (!registry.has(request.device) || request.data.method !== 'setSwitch' ||
            typeof request.data.params !== 'boolean') {
            return reply({ success: false, error: 'invalid_command' });
        }
        const key = JSON.stringify([request.device, id]);
        const previous = requests.get(key);
        if (previous) {
            if (previous.result) reply(previous.result);
            return;
        }
        // shortcut: keep recent RPC results in RAM, use durable storage if cross-session deduplication is required.
        const entry = {};
        requests.set(key, entry);
        command(request.device, request.data.params, 'thingsboard_rpc', result => {
            if (requests.get(key) !== entry) return;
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

    function publishReportedState(id) {
        const value = reportedState.get(id);
        if (!client.connected || !devices.get(id)?.ready || value === undefined ||
            value === lastPublishedState.get(id)) return;
        lastPublishedState.set(id, value);
        publish(id, { ts: Date.now(), values: { switch_state: value } });
    }

    function announce(id, sample, demo = false) {
        if (!client.connected || (!demo && !online.has(id))) return;
        const entry = devices.get(id);
        if (entry?.ready) {
            if (sample) publish(id, sample);
            return;
        }
        if (entry) {
            if (sample) entry.sample = sample;
            return;
        }
        const pending = { ready: false, sample };
        devices.set(id, pending);
        client.publish('v1/gateway/connect', JSON.stringify({ device: id, type: registry.get(id) || 'smart_switch' }),
            { qos: 1 }, error => {
                if (devices.get(id) !== pending) return;
                if (error || !client.connected) {
                    devices.delete(id);
                    return;
                }
                pending.ready = true;
                if (pending.sample) publish(id, pending.sample);
                delete pending.sample;
                publishReportedState(id);
            });
    }

    return {
        otaDemoApiVersion: 1,
        async checkOtaDemo() {
            const url = 'https://raw.githubusercontent.com/zronin-189/IoT_Smart_Home/dev/gateway/ota-demo/version.json';
            const response = await fetch(url, { cache: 'no-store', signal: AbortSignal.timeout(8000) });
            if (!response.ok) throw new Error('OTA demo manifest unavailable');
            return response.json();
        },
        reportOtaDemo(board) {
            const id = OTA_DEMO_DEVICES[board?.id];
            if (!id || board.device !== id || !/^v\d+\.\d+\.\d+$/.test(board.current || '') ||
                !['Wi-Fi', 'ESP-NOW qua S3'].includes(board.transport)) return;
            if (!client.connected) return;
            const cloud = board.cloud || 'Chưa kiểm tra';
            const entry = devices.get(id);
            if (entry?.ready && entry.otaDemoCurrent === board.current && entry.otaDemoCloud === cloud) return;
            announce(id, { ts: Date.now(), values: {
                ota_demo_current_version: board.current,
                ota_demo_cloud_version: cloud,
                ota_demo_mode: 'status-only',
                ota_demo_transport: board.transport
            } }, true);
            const registered = devices.get(id);
            if (registered?.ready) {
                registered.otaDemoCurrent = board.current;
                registered.otaDemoCloud = cloud;
            }
        },
        isReady() { return client.connected; },
        presence(id, active) {
            if (!registry.has(id)) return;
            if (active) {
                online.add(id);
                announce(id);
                return;
            }
            online.delete(id);
            reportedState.delete(id);
            lastPublishedState.delete(id);
            if (devices.delete(id) && client.connected) {
                client.publish('v1/gateway/disconnect', JSON.stringify({ device: id }), { qos: 1 });
            }
        },
        report(value, id = DEVICE) {
            if (!registry.has(id)) return;
            if (value === undefined) {
                reportedState.delete(id);
                lastPublishedState.delete(id);
            } else {
                reportedState.set(id, value);
            }
            publishReportedState(id);
        },
        send({ deviceId, timestamp, payload }) {
            announce(deviceId, { ts: timestamp, values: payload });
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
    return createAdapter(token, status, require('mqtt').connect, command, require('./sw02-ota').start);
}

module.exports = { start, createAdapter };
