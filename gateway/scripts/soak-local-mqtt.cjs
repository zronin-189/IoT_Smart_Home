'use strict';

const fs = require('node:fs');
const path = require('node:path');
const mqtt = require('mqtt');

const gatewayDir = path.resolve(__dirname, '..');
const durationMs = Number(process.argv[2] ?? 3_600_000);
const intervalMs = Number(process.argv[3] ?? 30_000);
const reportPath = process.argv[4] ?? path.join(gatewayDir, '.phase7-soak-summary.json');
if (!Number.isSafeInteger(durationMs) || durationMs < 10_000 || durationMs > 86_400_000 ||
    !Number.isSafeInteger(intervalMs) || intervalMs < 5_000 || intervalMs > 300_000) {
    throw new Error('Use duration 10000–86400000 ms and interval 5000–300000 ms.');
}

const config = fs.readFileSync(path.join(gatewayDir, 'mqtt', 'mosquitto.conf'), 'utf8');
const host = config.match(/^listener\s+1883\s+([^\s#]+)/m)?.[1];
if (!host || !/^(?:\d{1,3}\.){3}\d{1,3}$/.test(host)) throw new Error('Gateway LAN address is unavailable.');
const username = 'gateway';
const password = fs.readFileSync(path.join(gatewayDir, 'mqtt', 'gateway.password'), 'utf8').trim();
if (!password) throw new Error('Gateway MQTT credential is empty.');

const startedAt = new Date().toISOString();
const stats = {
    startedAt,
    durationMs,
    intervalMs,
    mqttConnects: 0,
    mqttDisconnects: 0,
    mqttErrors: 0,
    subscribeErrors: 0,
    telemetry: {},
    malformedTelemetry: 0,
    httpChecks: 0,
    httpFailures: 0,
};
const client = mqtt.connect(`mqtt://${host}:1883`, {
    username,
    password,
    clean: true,
    reconnectPeriod: 5_000,
    connectTimeout: 10_000,
});

client.on('connect', () => {
    stats.mqttConnects += 1;
    client.subscribe('home/+/telemetry', { qos: 1 }, error => {
        if (error) stats.subscribeErrors += 1;
    });
});
client.on('reconnect', () => {});
client.on('close', () => { stats.mqttDisconnects += 1; });
client.on('error', () => { stats.mqttErrors += 1; });
client.on('message', (topic, payload) => {
    const match = /^home\/([^/]+)\/telemetry$/.exec(topic);
    if (!match) return;
    let sample;
    try { sample = JSON.parse(payload.toString()); } catch { stats.malformedTelemetry += 1; return; }
    if (!sample || !Number.isSafeInteger(sample.seq) || sample.seq < 0) {
        stats.malformedTelemetry += 1;
        return;
    }
    const device = stats.telemetry[match[1]] ??= { count: 0, gaps: 0, firstSeq: null, lastSeq: null };
    if (device.firstSeq === null) device.firstSeq = sample.seq;
    if (device.lastSeq !== null && sample.seq > device.lastSeq + 1) device.gaps += sample.seq - device.lastSeq - 1;
    device.lastSeq = sample.seq;
    device.count += 1;
});

async function probeHttp() {
    stats.httpChecks += 1;
    try {
        const response = await fetch(`http://${host}:1880/flows`, { signal: AbortSignal.timeout(5_000) });
        if (!response.ok) { stats.httpFailures += 1; return; }
        const flows = await response.json();
        if (!Array.isArray(flows) || !flows.some(node => node.id === 'thingsboard-publish')) stats.httpFailures += 1;
    } catch {
        stats.httpFailures += 1;
    }
}

const probeTimer = setInterval(() => { void probeHttp(); }, intervalMs);
void probeHttp();
setTimeout(async () => {
    clearInterval(probeTimer);
    await new Promise(resolve => client.end(false, {}, resolve));
    stats.endedAt = new Date().toISOString();
    stats.totalTelemetry = Object.values(stats.telemetry).reduce((sum, item) => sum + item.count, 0);
    const temporaryPath = `${reportPath}.tmp`;
    fs.writeFileSync(temporaryPath, `${JSON.stringify(stats, null, 2)}\n`, { mode: 0o600 });
    fs.renameSync(temporaryPath, reportPath);
    console.log(JSON.stringify(stats));
}, durationMs);
