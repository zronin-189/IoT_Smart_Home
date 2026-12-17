const fs = require('node:fs');
const path = require('node:path');

const TOKEN_FILE = path.join(__dirname, 'mqtt', 'thingsboard.token');
const RPC_TOPIC = 'v1/gateway/rpc';
const SLOT_IDS = new Set([
    'INDOOR_ESP32_J3', 'INDOOR_ESP32_J4',
    'INDOOR_S3_J3', 'INDOOR_S3_J4',
    'OUTDOOR_ESP32_J3', 'OUTDOOR_ESP32_J4',
]);
const BOARD_DEVICES = Object.freeze({
    INDOOR_S3: 'S3_indoor',
    INDOOR_ESP32: 'base_indoor',
    OUTDOOR_ESP32: 'base_outdoor',
});
const OTA_DEMO_DEVICES = Object.freeze({
    INDOOR_S3: 'S3_indoor',
    INDOOR_ESP32: 'base_indoor',
    OUTDOOR_ESP32: 'base_outdoor',
});
const BOARD_PROFILE = 'smart_switch';
const BOARD_PRESENCE_IDS = Object.freeze({
    s3: 'INDOOR_S3',
    esp32: 'INDOOR_ESP32',
    outdoor: 'OUTDOOR_ESP32',
});
const { DEVICE, devices: registry } = require('./switch-control');

function slotParts(id) {
    const match = /^(INDOOR_S3|INDOOR_ESP32|OUTDOOR_ESP32)_(J3|J4)$/.exec(id);
    return match ? { boardId: match[1], port: match[2].toLowerCase() } : null;
}

function slotStatusLabel(kind, type, state, opto) {
    if (kind === 'empty') return 'Trống';
    if (kind === 'dht11') return 'DHT11';
    if (kind !== 'switch') return 'Module không hợp lệ';
    const name = type === 'light_switch' ? 'Công tắc đèn' :
        type === 'fan_switch' ? 'Công tắc quạt' : 'Công tắc';
    const stateLabel = typeof state === 'boolean' ? (state ? 'Bật' : 'Tắt') : 'Chưa rõ';
    const optoLabel = typeof opto === 'boolean' ? (opto ? 'Opto bật' : 'Opto tắt') : 'Opto chưa rõ';
    return `${name} · ${stateLabel} · ${optoLabel}`;
}

function createAdapter(token, status, connect, command, diagnostic = () => {}) {
    const client = connect('mqtts://mqtt.eu.thingsboard.cloud:8883', {
        username: token,
        rejectUnauthorized: true,
        clean: true,
        queueQoSZero: false,
        keepalive: 20,
        reschedulePings: false,
        reconnectPeriod: 5000,
        connectTimeout: 10000,
    });
    const devices = new Map();
    const requests = new Map();
    const online = new Set();
    const reportedState = new Map();
    const lastPublishedState = new Map();
    const slotKinds = new Map();
    const slotTypes = new Map();
    const slotStates = new Map();
    const lastTelemetryDiagnostic = new Map();
    const lastBoardPresence = new Map();
    let rpcReady = false;
    let connectionEpoch = 0;
    const trace = (event, fields = {}) => {
        try {
            diagnostic({ event, at: new Date().toISOString(), ...fields });
        } catch {}
    };
    client.on('connect', () => {
        const epoch = ++connectionEpoch;
        rpcReady = false;
        trace('transport_connected');
        for (const id of online) announce(id);
        client.subscribe(RPC_TOPIC, { qos: 1 }, (error, granted) => {
            if (epoch !== connectionEpoch || !client.connected) return;
            if (error || !granted?.length || granted[0].qos > 1) {
                trace('rpc_subscribe_failed', { code: error?.code || error?.name || 'not_granted' });
                status('RPC subscription failed');
                return;
            }
            rpcReady = true;
            trace('rpc_subscribed', { qos: granted[0].qos });
            status('online');
        });
    });
    client.on('close', () => {
        connectionEpoch += 1;
        rpcReady = false;
        devices.clear();
        requests.clear();
        lastPublishedState.clear();
        slotKinds.clear();
        slotTypes.clear();
        slotStates.clear();
        lastTelemetryDiagnostic.clear();
        lastBoardPresence.clear();
        trace('transport_closed');
        status('offline');
    });
    client.on('error', error => {
        trace('transport_error', { code: error?.code || error?.name || 'unknown' });
        if (!client.connected) status('connection error');
    });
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
        const boardId = Object.keys(BOARD_DEVICES).find(key => BOARD_DEVICES[key] === request.device);
        if (boardId && request.data.method === 'setSlotSwitch' &&
            ['J3', 'J4'].includes(request.data.params?.port) &&
            typeof request.data.params?.value === 'boolean') {
            const slot = `${boardId}_${request.data.params.port}`;
            const key = JSON.stringify([request.device, id]);
            const previous = requests.get(key);
            if (previous) {
                if (previous.result) reply(previous.result);
                return;
            }
            const entry = {};
            requests.set(key, entry);
            const finish = result => {
                if (requests.get(key) !== entry) return;
                entry.result = result;
                publishSlotAck(slot, id, result);
                reply(result);
            };
            if (slotKinds.get(slot) !== 'switch') {
                return finish({ success: false, error: 'module_not_switch' });
            }
            command(slot, request.data.params.value, 'thingsboard_rpc', finish);
            return;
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
        const fields = Object.keys(sample?.values || {}).sort();
        client.publish('v1/gateway/telemetry', JSON.stringify({ [id]: [sample] }), { qos: 0 }, error => {
            const now = Date.now();
            if (!error && now - (lastTelemetryDiagnostic.get(id) || 0) < 10000) return;
            lastTelemetryDiagnostic.set(id, now);
            trace(error ? 'telemetry_qos0_callback_error' : 'telemetry_qos0_callback', {
                device: id,
                sample_at: sample?.ts,
                fields,
                ...(error ? { code: error.code || error.name || 'unknown' } : {}),
            });
        });
    }

    function publishSlotTelemetry(id, timestamp, payload = {}) {
        const slot = slotParts(id);
        if (!slot) return;
        const { boardId, port } = slot;
        const deviceId = BOARD_DEVICES[boardId];
        const prefix = `${boardId.toLowerCase()}_${port}_`;
        const values = { [`${prefix}online`]: true };
        if (typeof payload.module_kind === 'string') {
            slotKinds.set(id, payload.module_kind);
            values[`${prefix}module_kind`] = payload.module_kind;
            if (payload.module_kind !== 'switch') {
                slotTypes.delete(id);
                slotStates.delete(id);
                values[`${prefix}opto`] = 'N/A';
            }
        }
        if (typeof payload.module_type === 'string') {
            values[`${prefix}module_type`] = payload.module_type;
            if (payload.module_type === 'light_switch' || payload.module_type === 'fan_switch') {
                slotTypes.set(id, payload.module_type);
            } else if (payload.module_type === 'dht11') {
                slotTypes.delete(id);
            }
        }
        if (typeof payload.firmware_version === 'string' && /^[\w.+-]{1,40}$/.test(payload.firmware_version)) {
            values[`${prefix}firmware_version`] = payload.firmware_version;
        }
        if (payload.ota_demo_mode === 'status-only') values[`${prefix}ota_demo_mode`] = payload.ota_demo_mode;
        if (payload.ota_demo_transport === 'wifi' || payload.ota_demo_transport === 'espnow-via-s3') {
            values[`${prefix}ota_demo_transport`] = payload.ota_demo_transport;
        }
        for (const key of ['switch_state', 'commanded_state', 'opto']) {
            if (typeof payload[key] === 'boolean' && (key !== 'opto' || slotKinds.get(id) === 'switch')) {
                values[`${prefix}${key}`] = payload[key];
                if (key === 'switch_state' || key === 'opto') {
                    const state = slotStates.get(id) || {};
                    state[key] = payload[key];
                    slotStates.set(id, state);
                }
            }
        }
        const kind = slotKinds.get(id);
        if (kind) {
            const state = slotStates.get(id) || {};
            values[`${prefix}status`] = slotStatusLabel(kind, slotTypes.get(id), state.switch_state, state.opto);
        }
        // The current Node-RED flow flattens DHT samples before calling this adapter.
        // Accept both that shape and the original validated MQTT payload shape.
        const temperature = Number.isFinite(payload.dht11_temperature) ?
            payload.dht11_temperature : payload.temperature;
        const humidity = Number.isFinite(payload.dht11_humidity) ?
            payload.dht11_humidity : payload.humidity;
        if (payload.sensor_kind === 'dht11' ||
            (Number.isFinite(temperature) && Number.isFinite(humidity))) {
            slotKinds.set(id, 'dht11');
            slotTypes.delete(id);
            slotStates.delete(id);
            values[`${prefix}module_kind`] = 'dht11';
            values[`${prefix}opto`] = 'N/A';
            values[`${prefix}status`] = 'DHT11';
            if (Number.isFinite(temperature)) values[`${prefix}dht11_temperature`] = temperature;
            if (Number.isFinite(humidity)) values[`${prefix}dht11_humidity`] = humidity;
        }
        const sample = { ts: timestamp, values };
        online.add(deviceId);
        announce(deviceId, sample);
    }

    function publishSlotPresence(id, active) {
        const slot = slotParts(id);
        if (!slot) return;
        const deviceId = BOARD_DEVICES[slot.boardId];
        const portPrefix = `${slot.boardId.toLowerCase()}_${slot.port}_`;
        if (active) {
            online.add(deviceId);
            announce(deviceId, {
                ts: Date.now(),
                values: { [`${portPrefix}online`]: true },
            });
            return;
        }
        const values = {
            [`${portPrefix}online`]: false,
            [`${portPrefix}status`]: 'Mất kết nối',
            [`${portPrefix}module_kind`]: 'offline',
            [`${portPrefix}opto`]: 'N/A',
        };
        publish(deviceId, { ts: Date.now(), values });
        slotKinds.delete(id);
        slotTypes.delete(id);
        slotStates.delete(id);
    }

    function publishBoardPresence(boardId, active, timestamp = Date.now()) {
        const deviceId = BOARD_DEVICES[boardId];
        if (!deviceId || !client.connected) return;
        if (lastBoardPresence.get(boardId) !== active) {
            lastBoardPresence.set(boardId, active);
            trace('board_presence', { board: boardId, device: deviceId, online: active, observed_at: timestamp });
        }
        const values = {};
        for (const port of ['j3', 'j4']) {
            const prefix = `${boardId.toLowerCase()}_${port}_`;
            values[`${prefix}online`] = active;
            if (!active) {
                values[`${prefix}status`] = 'Mất kết nối';
                values[`${prefix}module_kind`] = 'offline';
                values[`${prefix}opto`] = 'N/A';
            }
        }
        if (active) {
            online.add(deviceId);
            announce(deviceId, { ts: timestamp, values });
            return;
        }
        publish(deviceId, { ts: timestamp, values });
        online.delete(deviceId);
        slotKinds.delete(`${boardId}_J3`);
        slotKinds.delete(`${boardId}_J4`);
        slotTypes.delete(`${boardId}_J3`);
        slotTypes.delete(`${boardId}_J4`);
        slotStates.delete(`${boardId}_J3`);
        slotStates.delete(`${boardId}_J4`);
        if (devices.delete(deviceId)) {
            trace('child_disconnect_sent', { device: deviceId });
            client.publish('v1/gateway/disconnect', JSON.stringify({ device: deviceId }), { qos: 1 }, error => {
                trace(error ? 'child_disconnect_puback_error' : 'child_disconnect_puback', {
                    device: deviceId,
                    ...(error ? { code: error.code || error.name || 'unknown' } : {}),
                });
            });
        }
    }

    function publishSlotAck(id, requestId, result = {}) {
        const slot = slotParts(id);
        if (!slot) return;
        const deviceId = BOARD_DEVICES[slot.boardId];
        const prefix = `${slot.boardId.toLowerCase()}_${slot.port}_`;
        const values = {
            [`${prefix}last_ack_success`]: result.success === true,
        };
        if (typeof result.switch_state === 'boolean') values[`${prefix}last_ack_switch_state`] = result.switch_state;
        if (typeof result.error === 'string') values[`${prefix}last_ack_error`] = result.error;
        announce(deviceId, { ts: Date.now(), values });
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
        const type = registry.get(id) || (Object.values(BOARD_DEVICES).includes(id) ? BOARD_PROFILE : undefined);
        trace('child_connect_sent', { device: id, type });
        client.publish('v1/gateway/connect', JSON.stringify({ device: id, type }),
            { qos: 1 }, error => {
                if (devices.get(id) !== pending) return;
                if (error || !client.connected) {
                    trace('child_connect_puback_error', { device: id, code: error?.code || error?.name || 'disconnected' });
                    devices.delete(id);
                    return;
                }
                pending.ready = true;
                trace('child_connect_puback', { device: id });
                if (pending.sample) publish(id, pending.sample);
                delete pending.sample;
                publishReportedState(id);
            });
    }

    return {
        otaDemoApiVersion: 1,
        async checkOtaDemo() {
            const url = 'https://raw.githubusercontent.com/zronin-189/IoT_Smart_Home/OTA/version.json';
            const response = await fetch(url, { cache: 'no-store', signal: AbortSignal.timeout(8000) });
            if (!response.ok) throw new Error('OTA demo manifest unavailable');
            return response.json();
        },
        reportOtaDemo(board) {
            const id = OTA_DEMO_DEVICES[board?.id];
            if (!id || board.device !== id || !/^v\d+\.\d+\.\d+$/.test(board.current || '')) return;
            if (!client.connected) return;
            announce(id, undefined, true);
            const entry = devices.get(id);
            const cloud = board.cloud || 'Chưa kiểm tra';
            if (!entry?.ready || (entry.otaDemoCurrent === board.current && entry.otaDemoCloud === cloud)) return;
            publish(id, { ts: Date.now(), values: {
                ota_demo_current_version: board.current,
                ota_demo_cloud_version: cloud,
                ota_demo_mode: 'status-only',
                ota_demo_transport: board.transport
            } });
            entry.otaDemoCurrent = board.current;
            entry.otaDemoCloud = cloud;
        },
        isReady() {
            // This signal drives the S3 internet/backup mode heartbeat. Keep it
            // tied to cloud transport availability; RPC subscription health is
            // reported separately through the adapter status callback.
            return client.connected;
        },
        presence(id, active) {
            if (SLOT_IDS.has(id)) {
                publishSlotPresence(id, active);
                return;
            }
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
            if (SLOT_IDS.has(id)) {
                if (typeof value === 'boolean') {
                    // The flow's switch-control reports confirmed switch state independently of telemetry.
                    const knownKind = slotKinds.get(id);
                    if (knownKind !== 'dht11' && knownKind !== 'empty' && knownKind !== 'invalid') {
                        publishSlotTelemetry(id, Date.now(), { module_kind: 'switch', switch_state: value });
                    }
                }
                return;
            }
            if (!registry.has(id)) return;
            if (value === undefined) {
                reportedState.delete(id);
                lastPublishedState.delete(id);
            } else {
                reportedState.set(id, value);
            }
            publishReportedState(id);
        },
        reportPortPresence({ board, boardOnline, observedAt }) {
            if (!client.connected || !Object.hasOwn(BOARD_PRESENCE_IDS, board) ||
                typeof boardOnline !== 'boolean' || !Number.isFinite(observedAt)) return;
            publishBoardPresence(BOARD_PRESENCE_IDS[board], boardOnline, observedAt);
        },
        send({ deviceId, boardId, timestamp, payload }) {
            if (SLOT_IDS.has(deviceId)) {
                const slot = slotParts(deviceId);
                if (boardId && slot?.boardId !== boardId) return;
                publishSlotTelemetry(deviceId, timestamp, payload);
                return;
            }
            announce(deviceId, { ts: timestamp, values: payload });
        },
        close() {
            connectionEpoch += 1;
            rpcReady = false;
            devices.clear();
            requests.clear();
            slotKinds.clear();
            slotTypes.clear();
            slotStates.clear();
            client.end(true);
        },
    };
}

function start(status, command, diagnostic = event => console.warn('TB_DIAG ' + JSON.stringify(event))) {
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
    return createAdapter(token, status, require('mqtt').connect, command, diagnostic);
}

module.exports = { start, createAdapter };
