'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const { EventEmitter } = require('node:events');

const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'smarthome-evidence-'));
process.env.SMART_HOME_EVIDENCE_DIR = scratch;
const evidence = require('../evidence');
try {
    const flow = require('../flows.json');
    const nodes = new Map(flow.map(node => [node.id, node]));
    const diagnosticInput = nodes.get('test-diag-mqtt');
    const diagnosticRoute = nodes.get('test-diag-route');
    const debugIds = ['device-diag-s3-mqtt', 'device-diag-indoor', 'device-diag-outdoor'];
    assert.equal(diagnosticInput.topic, 'home/+/status');
    assert.deepEqual(diagnosticRoute.wires, [['gateway-heartbeat-count']]);
    assert.equal(nodes.get('indoor-debug-mqtt').topic, 'home/INDOOR_ESP32_J3/status');
    assert.deepEqual(nodes.get('indoor-debug-count').wires, [['gateway-heartbeat-count']]);
    const diagnosticLinks = ['devdiag-s3-mqtt', 'devdiag-indoor', 'devdiag-s3-outdoor'];
    assert.deepEqual(nodes.get('gateway-heartbeat-count').wires, diagnosticLinks.map(id => [id + '-out']));
    for (const [index, id] of diagnosticLinks.entries()) {
        assert.deepEqual(nodes.get(id + '-in').wires, [[debugIds[index]]]);
    }
    assert.equal(nodes.has('test-evidence-page'), false);
    assert.match(nodes.get(debugIds[0]).format, /timeout/);
    assert.match(nodes.get(debugIds[2]).format, /loss_pct/);
    const router = nodes.get('thingsboard-publish');
    const slots = new Map();
    const context = { get: key => slots.get(key), set: (key, value) => slots.set(key, value) };
    const locals = new Map();
    const flowContext = { get: key => locals.get(key), set: (key, value) => locals.set(key, value) };
    const controls = require('../switch-control');
    const globals = {
        evidence,
        startThingsBoard: () => ({ close() {}, report() {}, send() {}, presence() {} }),
        deviceRegistry: controls.devices,
        createSwitchControl: controls.create,
    };
    const messages = [];
    const node = { send: outputs => messages.push(outputs), status() {}, log() {}, warn: assert.fail };
    const startup = new Function('node', 'context', 'flow', 'global', 'setInterval', router.initialize);
    const handle = new Function('msg', 'node', 'context', 'flow', 'global', router.func);
    const global = { get: key => globals[key] };
    startup(node, context, flowContext, global, () => 0);
    const send = (topic, payload) => handle({ topic, payload }, node, context, flowContext, global);
    const slot = 'INDOOR_ESP32_J3';
    const topic = 'home/' + slot;
    send(topic + '/status', '{"online":true,"module_kind":"switch"}');
    send(topic + '/state', '{"switch_state":false}');
    send('control/local/' + slot, true);
    const sent = messages.find(outputs => outputs[0]?.topic === topic + '/cmd')[0];
    const { request_id } = JSON.parse(sent.payload);
    send(topic + '/ack', '{"request_id":"mismatch","success":true,"switch_state":true}');
    assert.deepEqual(evidence.response({ format: 'trace', request: request_id })[2].map(event => event.event),
        ['dispatch', 'request']);
    send(topic + '/ack', JSON.stringify({ request_id, success: true, switch_state: true }));
    assert.deepEqual(evidence.response({ format: 'trace', request: request_id })[2].map(event => event.event),
        ['result', 'ack', 'dispatch', 'request']);
    send(topic + '/status', '{"online":false,"module_kind":"switch"}');
    send('control/local/' + slot, false);
    assert.equal(evidence.response({ format: 'trace', device: slot })[2][0].result, 'offline');
    send(topic + '/status', '{"online":true,"module_kind":"switch"}');
    send(topic + '/state', '{"switch_state":true}');
    const nativeTimeout = globalThis.setTimeout;
    let expire;
    try {
        globalThis.setTimeout = callback => { expire = callback; };
        send('control/local/' + slot, false);
    } finally {
        globalThis.setTimeout = nativeTimeout;
    }
    expire();
    assert.equal(evidence.response({ format: 'trace', device: slot })[2][0].result, 'timeout');
    assert(!evidence.response({ format: 'trace' })[2].some(event => event.token));

    const id = randomUUID();
    const diagnosticSample = {
        schema_version: 1, board_id: 'INDOOR_S3', uptime_s: 100,
        boards: [
            { board_id: 'INDOOR_ESP32', online: true, age_s: 1, connected_sec: 90, disconnect_count: 1, rx_packets: 500, lost_packets: 5, restart_count: 0, loss_pct: 1 },
            { board_id: 'OUTDOOR_ESP32', online: true, age_s: 2, connected_sec: 80, disconnect_count: 2, rx_packets: 450, lost_packets: 9, restart_count: 1, loss_pct: 2 },
        ],
        links: { wifi: { online: true, connected_sec: 95, disconnect_count: 1 }, mqtt: { online: true, connected_sec: 85, disconnect_count: 2 } },
        espnow_commands: { requested: 10, acknowledged: 8, timeout: 1, failed: 1, ack_pct: 80, timeout_pct: 10 },
    };
    const normalized = evidence.normalizeDiagnostics(diagnosticSample, '2026-12-19T00:00:00.000Z');
    assert.equal(normalized.boards.OUTDOOR_ESP32.lost_packets, 9);
    assert.equal(evidence.normalizeDiagnostics({ ...diagnosticSample, boards: [] }), null);
    const routeMessage = { topic: 'home/INDOOR_S3_J3/status', payload: JSON.stringify({ diagnostics: diagnosticSample }), retain: false };
    const route = new Function('msg', 'context', 'node', diagnosticRoute.func);
    const routeContext = new Map();
    const measurement = { get: key => routeContext.get(key), set: (key, value) => routeContext.set(key, value) };
    const runRoute = msg => route(msg, measurement, { warn: assert.fail });
    const routeOutput = runRoute(routeMessage);
    assert.equal(routeOutput.diagnostics.espnow_commands.ack_pct, null);
    assert.equal(routeOutput.diagnostics.boards.OUTDOOR_ESP32.lost_packets, 0);
    const updated = structuredClone(diagnosticSample);
    updated.espnow_commands = { requested: 12, acknowledged: 9, timeout: 2, failed: 1, ack_pct: 75, timeout_pct: 16.7 };
    assert.equal(runRoute({ ...routeMessage, payload: { diagnostics: updated } }).diagnostics.espnow_commands.ack_pct, 50);
    assert.equal(runRoute({ resetMeasurement: true }), null);
    assert.equal(runRoute({ ...routeMessage, payload: { diagnostics: updated } }).diagnostics.espnow_commands.acknowledged, 0);

    const board = { received: 500, gaps: null, offline: 0, stale: 0, reconnects: 0, offlineMs: 0,
        firstSeenMs: 100, lastSeenMs: 89_999_100 };
    const report = {
        id, source: 'fixture', status: 'completed', startedAt: new Date().toISOString(),
        updatedAt: new Date().toISOString(), intervalMs: 5000, elapsedMs: 90_000_000, mqttObservedMs: 90_000_000,
        mqttDisconnects: 0, httpChecks: 1, httpFailures: 0, httpMissed: 0, rawComplete: true, timeline: [],
        s3Diagnostics: normalized,
        s3CommandTotals: { requested: 10, acknowledged: 8, timeout: 1, failed: 1, ack_pct: 80, timeout_pct: 10 },
        boards: Object.fromEntries(Object.keys(evidence.boards).map(id => [id, board])),
    };
    fs.mkdirSync(evidence.runPath(id));
    evidence.writeReport(report);
    assert.equal(evidence.response({})[2].latest, id);
    assert.match(evidence.criterion(report), /^Chưa đạt/);
    assert.equal(evidence.cloud(report), null);
    assert.equal(evidence.response({ id: '../commands' })[0], 400);
    assert.match(evidence.response({ id, format: 'html' })[2], /Mô phỏng/);
    assert.match(evidence.response({ id, format: 'csv' })[2], /"500"/);
    assert.match(evidence.response({ id, format: 'html' })[2], /Chưa đo/);
    assert.match(evidence.response({ id, format: 'html' })[2], /1%/);
    assert.match(evidence.response({ id, format: 'html' })[2], /Tỉ lệ ACK 80.0%/);
    assert.match(evidence.response({ id, format: 'csv' })[2], /commands_ack_pct/);
    assert.match(evidence.criterion({ ...report, source: 'hardware', mqttObservedMs: 86_400_000 }), /^Chưa đạt/);
    assert.match(evidence.criterion({ ...report, source: 'hardware' }), /^Đạt/);
    assert.match(evidence.criterion({ ...report, source: 'hardware', boards: {
        ...report.boards, OUTDOOR_ESP32: { ...board, firstSeenMs: 3_600_000 },
    } }), /^Chưa đạt/);

    const client = new EventEmitter();
    client.connected = true;
    client.subscribe = (_topic, options, callback) => callback(null, [{ qos: options.qos }]);
    client.end = () => {};
    const published = [];
    client.publish = (topic, data, _options, callback = () => {}) => {
        published.push([topic, JSON.parse(data)]); callback(null);
    };
    const adapter = require('../thingsboard').createAdapter('fixture', () => {}, () => client, () => {});
    client.emit('connect');
    assert(adapter.reportEvidence(evidence.cloud({ ...report, source: 'hardware' })));
    const values = published.find(([topic]) => topic === 'v1/gateway/telemetry')[1].S3_indoor[0].values;
    const widgets = Object.values(require('../../thingsboard/test-evidence-dashboard.json').configuration.widgets);
    for (const widget of widgets) {
        const [key] = widget.config.datasources[0].dataKeys;
        assert(Object.hasOwn(values, key.name), key.name);
    }
    assert.equal(values.evidence_run_id, id);
    console.log('PASS: gateway request/dispatch/ACK/result, rejected ACK ID, offline, timeout, report view, CSV/HTML, cloud fixture mapping');
} finally {
    fs.rmSync(scratch, { recursive: true, force: true });
}
