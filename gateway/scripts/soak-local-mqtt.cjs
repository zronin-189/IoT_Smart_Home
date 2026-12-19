'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const mqtt = require('mqtt');
const evidence = require('../evidence');

const durationMs = Number(process.argv[2] ?? 3_600_000);
const intervalMs = Number(process.argv[3] ?? 30_000);
const reportPath = process.argv[4]; // Optional compatibility copy for the old CLI.
const source = process.env.SMART_HOME_RUN_SOURCE || 'unknown';
if (!Number.isSafeInteger(durationMs) || durationMs < 10_000 || durationMs > 604_800_000 ||
    !Number.isSafeInteger(intervalMs) || intervalMs < 5_000 || intervalMs > 300_000 ||
    !['hardware', 'fixture', 'unknown'].includes(source)) {
    throw new Error('Use duration 10000–604800000 ms, interval 5000–300000 ms and source hardware/fixture/unknown.');
}

const broker = new URL(process.env.SMART_HOME_MQTT_URL || `mqtt://${process.env.SMART_HOME_MQTT_HOST || '127.0.0.1'}:1883`);
if (broker.protocol !== 'mqtt:' || broker.username || broker.password) throw new Error('Use a bare MQTT broker URL.');
const httpUrl = process.env.SMART_HOME_HEALTH_URL || 'http://127.0.0.1:1880/dashboard/devices';
const password = fs.readFileSync(process.env.SMART_HOME_MQTT_PASSWORD_FILE ||
    path.resolve(__dirname, '../mqtt/gateway.password'), 'utf8').trim();
if (!password) throw new Error('Gateway MQTT credential is empty.');

const id = randomUUID();
const dir = evidence.runPath(id);
const eventsFile = path.join(dir, 'events.jsonl');
fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
const origin = performance.now();
const elapsed = () => Math.floor(performance.now() - origin);
const stats = {
    id, startedAt: new Date().toISOString(), updatedAt: new Date().toISOString(),
    source, durationMs, intervalMs, elapsedMs: 0, status: 'running',
    mqttObservedMs: 0, mqttConnects: 0, mqttDisconnects: 0, mqttErrors: 0,
    subscribeErrors: 0, malformedTelemetry: 0, malformedDiagnostics: 0, simulatedIgnored: 0,
    httpChecks: 0, httpFailures: 0, httpMissed: 0, rawComplete: true, timeline: [],
    s3Diagnostics: null,
    boards: Object.fromEntries(Object.keys(evidence.boards).map(board => [board, {
        received: 0, gaps: null, duplicates: 0, offline: 0, stale: 0, reconnects: 0,
        offlineMs: 0, firstSeen: null, lastSeen: null, firstSeenMs: null, lastSeenMs: null,
    }])),
};
const states = new Map(Object.keys(stats.boards).map(board => [board, { online: null, last: null, offlineAt: null }]));
const cursors = new Map();
let observedFrom = null;
let closedIntervals = 0;
let eventBytes = 0;
let stopping = false;
let probe = null;

function record(event, details = {}, label) {
    const entry = { at: new Date().toISOString(), elapsedMs: elapsed(), event, ...details };
    if (label) {
        stats.timeline.push({ at: entry.at, board: details.board, label });
        if (stats.timeline.length > 100) stats.timeline.shift();
    }
    if (!stats.rawComplete) return;
    eventBytes += Buffer.byteLength(JSON.stringify(entry)) + 1;
    if (eventBytes > 64 * 1024 * 1024) {
        stats.rawComplete = false;
        evidence.append(eventsFile, { ...entry, event: 'log_limit' });
        return;
    }
    evidence.append(eventsFile, entry);
}

function transition(board, online, reason) {
    const state = states.get(board);
    if (state.online === online) return;
    const now = elapsed();
    const summary = stats.boards[board];
    if (online === true && state.online === false) {
        summary.reconnects++;
        summary.offlineMs += now - state.offlineAt;
    }
    if (online === false) {
        summary[reason === 'stale' ? 'stale' : 'offline']++;
        state.offlineAt = now;
    }
    state.online = online;
    const label = online === true ? 'Có tín hiệu' : online === false ?
        (reason === 'stale' ? 'Quá hạn nhận bản tin' : 'Board báo offline') : 'Không quan sát được';
    record('presence', { board, online, reason }, label);
}

function checkpoint(status = 'running') {
    stats.status = status;
    stats.elapsedMs = elapsed();
    stats.updatedAt = new Date().toISOString();
    stats.mqttObservedMs = closedIntervals + (observedFrom === null ? 0 : stats.elapsedMs - observedFrom);
    const snapshot = structuredClone(stats);
    for (const [board, state] of states) {
        if (state.online === false) snapshot.boards[board].offlineMs += stats.elapsedMs - state.offlineAt;
    }
    evidence.writeReport(snapshot);
    return snapshot;
}

function observeS3Diagnostics(input) {
    const snapshot = evidence.normalizeDiagnostics(input);
    if (!snapshot) { stats.malformedDiagnostics++; return; }
    stats.s3Diagnostics = snapshot;
    record('s3_diagnostics', { snapshot });
}

const client = mqtt.connect(broker.href, {
    username: 'gateway', password, clean: true, reconnectPeriod: 5000, connectTimeout: 5000,
});
client.on('connect', () => {
    stats.mqttConnects++;
    client.subscribe(['home/+/telemetry', 'home/+/status'], { qos: 1 }, (error, granted) => {
        if (stopping) return;
        if (!client.connected || error || granted?.length !== 2 || granted.some(entry => entry.qos > 1)) {
            stats.subscribeErrors++;
            record('subscribe_error', {}, 'Không đăng ký được topic MQTT');
            return;
        }
        observedFrom = elapsed();
        cursors.clear();
        record('mqtt_ready', {}, 'Bắt đầu nhận bản tin MQTT');
    });
});
function endObservation() {
    if (observedFrom !== null) closedIntervals += elapsed() - observedFrom;
    observedFrom = null;
}
client.on('close', () => {
    if (stopping) return;
    stats.mqttDisconnects++;
    endObservation();
    record('mqtt_closed', {}, 'Mất kết nối MQTT. Không quan sát được các board.');
    for (const [board, state] of states) {
        if (state.online === false) stats.boards[board].offlineMs += elapsed() - state.offlineAt;
        transition(board, null, 'observer_disconnected');
    }
});
client.on('error', () => {
    if (!stopping) { stats.mqttErrors++; record('mqtt_error', {}, 'Kết nối MQTT báo lỗi'); }
});
client.on('message', (topic, payload, packet) => {
    if (observedFrom === null || packet.retain || stopping) return;
    const match = /^home\/((INDOOR_S3|INDOOR_ESP32|OUTDOOR_ESP32)_J[34])\/(telemetry|status)$/.exec(topic);
    if (!match) return;
    const [, slot, board, kind] = match;
    let sample;
    try { if (payload.length <= 4096) sample = JSON.parse(payload.toString()); } catch {}
    if (!sample || typeof sample !== 'object' ||
        (kind === 'telemetry' && (!Number.isSafeInteger(sample.seq) || sample.seq < 0)) ||
        (kind === 'status' && typeof sample.online !== 'boolean') ||
        (sample.board_id !== undefined && sample.board_id !== board)) {
        if (kind === 'telemetry') stats.malformedTelemetry++;
        record('invalid_message', { board, slot, kind });
        return;
    }
    if (sample.simulated === true && source === 'hardware') { stats.simulatedIgnored++; return; }
    if (kind === 'telemetry' && source === 'hardware' && sample.simulated !== false) {
        stats.simulatedIgnored++; return;
    }
    const state = states.get(board);
    const summary = stats.boards[board];
    if (kind === 'telemetry' || sample.online) state.last = elapsed();
    if (kind === 'status') transition(board, sample.online, 'status');
    if (kind === 'status' && board === 'INDOOR_S3' && sample.diagnostics) observeS3Diagnostics(sample.diagnostics);
    if (kind !== 'telemetry') return;
    transition(board, true, 'telemetry');
    const at = new Date().toISOString();
    summary.received++;
    summary.firstSeen ??= at;
    summary.lastSeen = at;
    summary.firstSeenMs ??= state.last;
    summary.lastSeenMs = state.last;
    const boot = typeof sample.boot_id === 'string' && /^[\w-]{1,64}$/.test(sample.boot_id) ? sample.boot_id : null;
    const uptime = Number.isSafeInteger(sample.uptime_s) && sample.uptime_s >= 0 ? sample.uptime_s : null;
    const counterKey = slot + ':' + boot;
    // The existing schema-2 counter is shared across slots. Count missing packets
    // only when a future or fixture stream explicitly declares a per-slot counter.
    if (sample.seq_scope === 'slot' && boot !== null) {
        const previous = cursors.get(counterKey);
        summary.gaps ??= 0;
        if (previous !== undefined && sample.seq > previous + 1) {
            summary.gaps += sample.seq - previous - 1;
            record('sequence_gap', { board, slot, boot, after: previous, before: sample.seq }, 'Khoảng trống số thứ tự');
        } else if (sample.seq === previous) summary.duplicates++;
        // Keep a bounded high-water mark per slot across reboot.
        if (!cursors.has(counterKey)) {
            for (const key of cursors.keys()) if (key.startsWith(slot + ':')) cursors.delete(key);
        }
        if (previous === undefined || sample.seq > previous) cursors.set(counterKey, sample.seq);
    }
    record('telemetry', { board, slot, seq: sample.seq, uptime, boot, simulated: sample.simulated === true });
});

function checkFreshness() {
    if (observedFrom === null) return;
    for (const [board, state] of states) {
        if (state.online === true && elapsed() - state.last >= evidence.freshnessMs) transition(board, false, 'stale');
    }
}
function probeHttp() {
    if (probe) return;
    stats.httpChecks++;
    probe = (async () => {
        let ok = false;
        try {
            const response = await fetch(httpUrl, { redirect: 'manual', signal: AbortSignal.timeout(4000) });
            ok = response.ok;
            await response.body?.cancel();
        } catch {}
        if (!ok) stats.httpFailures++;
        record('http_health', { ok }, ok ? undefined : 'HTTP dashboard không phản hồi đúng');
    })().finally(() => { probe = null; });
}
let lastProbe = 0;
const timer = setInterval(() => {
    checkFreshness();
    if (elapsed() >= lastProbe + intervalMs) {
        if (elapsed() >= lastProbe + 2 * intervalMs) stats.httpMissed += Math.floor((elapsed() - lastProbe) / intervalMs) - 1;
        lastProbe = elapsed();
        probeHttp();
        checkpoint();
    }
}, 1000);
async function finish(status) {
    if (stopping) return;
    stopping = true;
    clearInterval(timer);
    clearTimeout(deadline);
    await probe;
    checkFreshness();
    const final = checkpoint(status);
    endObservation();
    client.end(true);
    if (reportPath) {
        fs.writeFileSync(reportPath + '.tmp', JSON.stringify(final, null, 2) + '\n', { mode: 0o600 });
        fs.renameSync(reportPath + '.tmp', reportPath);
    }
    console.log(JSON.stringify({ report: path.join(dir, 'summary.json'), id, status, elapsedMs: final.elapsedMs }));
}
process.once('SIGINT', () => { void finish('stopped'); });
process.once('SIGTERM', () => { void finish('stopped'); });
// Record exactly the requested wall session; MQTT observation time is measured separately.
const deadline = setTimeout(() => { void finish('completed'); }, durationMs);
record('run_start', { id, source }, 'Bắt đầu đợt đo');
checkpoint();
probeHttp();
console.log('Đang ghi đợt đo ' + id + ' tại ' + dir);
