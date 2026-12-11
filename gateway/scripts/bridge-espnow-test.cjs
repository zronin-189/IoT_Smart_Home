#!/usr/bin/env node
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const mqtt = require('mqtt');
const { SerialPort } = require('serialport');
const { ReadlineParser } = require('@serialport/parser-readline');

const serialPath = process.argv[2];
if (!serialPath) throw new Error('Usage: node bridge-espnow-test.cjs SERIAL_PORT');

const root = path.resolve(__dirname, '../..');
const password = fs.readFileSync(path.join(root, 'gateway/mqtt/esp.password'), 'utf8').trim();
const brokerConfig = fs.readFileSync(path.join(root, 'gateway/mqtt/mosquitto.conf'), 'utf8');
const brokerHost = process.env.SMART_HOME_MQTT_HOST || brokerConfig.match(/^listener\s+1883\s+(\S+)/m)?.[1];
if (!brokerHost) throw new Error('Set SMART_HOME_MQTT_HOST or configure listener 1883 in gateway/mqtt/mosquitto.conf.');
const expectedSources = new Set(['thingsboard_rpc_mock', 'node_red_mock']);
const seenAcks = new Set();
const commandQueue = [];
let pending = null;
let serialSequence = null;
let telemetryCount = 0;
let finished = false;
const startedAt = Date.now();

const serial = new SerialPort({ path: serialPath, baudRate: 115200, autoOpen: false });
const parser = serial.pipe(new ReadlineParser({ delimiter: '\n' }));
const client = mqtt.connect(`mqtt://${brokerHost}:1883`, {
  username: 'esp',
  password,
  clientId: `espnow-test-bridge-${process.pid}`,
  protocolVersion: 4,
  connectTimeout: 5000,
  reconnectPeriod: 0,
  clean: true
});

function publish(topic, payload, options = {}) {
  return new Promise((resolve, reject) => client.publish(topic, JSON.stringify(payload), { qos: 1, ...options }, error => error ? reject(error) : resolve()));
}

function completeIfReady() {
  if (finished || seenAcks.size !== expectedSources.size || telemetryCount < 1) return;
  finished = true;
  console.log(`E2E_PASS ack_sources=${[...seenAcks].sort().join(',')} telemetry_samples=${telemetryCount}`);
  shutdown(0);
}

function fail(message) {
  if (finished) return;
  finished = true;
  console.error(`E2E_FAIL ${message}`);
  shutdown(1);
}

function shutdown(code) {
  clearTimeout(watchdog);
  client.end(true);
  if (serial.isOpen) serial.close(() => { process.exitCode = code; });
  else process.exitCode = code;
}

function sendNextCommand() {
  if (finished || pending || commandQueue.length === 0) return;
  pending = { ...commandQueue.shift(), serialId: null };
  serialSequence = null;
  serial.write(`OUT ${pending.value ? 'ON' : 'OFF'}\n`, error => {
    if (error) fail(`serial_write:${error.message}`);
  });
}

client.on('connect', () => {
  client.subscribe('home/SW01/cmd', { qos: 1 }, error => {
    if (error) return fail(`mqtt_subscribe:${error.message}`);
    serial.open(openError => {
      if (openError) return fail(`serial_open:${openError.message}`);
      console.log(`BRIDGE_READY mqtt=${brokerHost}:1883 serial=${serialPath} baud=115200`);
    });
  });
});
client.on('error', error => fail(`mqtt:${error.message}`));
serial.on('error', error => fail(`serial:${error.message}`));

client.on('message', (topic, raw) => {
  let command;
  try { command = JSON.parse(raw.toString()); } catch { return fail('invalid_json_command'); }
  if (topic !== 'home/SW01/cmd' || typeof command.request_id !== 'string' ||
      command.action !== 'set_switch' || typeof command.value !== 'boolean' ||
      !expectedSources.has(command.source)) return fail('invalid_or_unexpected_command');
  commandQueue.push({ requestId: command.request_id, source: command.source, value: command.value });
  console.log(`CMD_RX source=${command.source} request_id=${command.request_id} value=${command.value ? 'ON' : 'OFF'}`);
  sendNextCommand();
});

parser.on('data', line => {
  const text = line.trim();
  let match = text.match(/^CMD outdoor request=(\d+) switch=(ON|OFF)$/);
  if (match && pending) {
    serialSequence = Number(match[1]);
    pending.serialId = serialSequence;
    return;
  }

  match = text.match(/^ACK outdoor request=(\d+) switch=(ON|OFF)$/);
  if (match && pending && Number(match[1]) === serialSequence) {
    const switchName = match[2];
    const switchState = switchName === 'ON';
    const done = pending;
    pending = null;
    serialSequence = null;
    Promise.all([
      publish('home/SW01/ack', { request_id: done.requestId, success: switchState === done.value, switch_state: switchState, source: done.source, simulated: true }),
      publish('home/SW01/state', { switch_state: switchState, request_id: done.requestId, source: done.source, simulated: true }, { retain: true })
    ]).then(() => {
      if (switchState !== done.value) return fail('ack_state_mismatch');
      seenAcks.add(done.source);
      console.log(`ACK_TX source=${done.source} request_id=${done.requestId} switch=${switchName}`);
      completeIfReady();
      sendNextCommand();
    }).catch(error => fail(`mqtt_publish_ack:${error.message}`));
    return;
  }

  match = text.match(/^TELEMETRY outdoor seq=(\d+) temp=([\d.]+)C humidity=([\d.]+)% switch=(ON|OFF) simulated=1$/);
  if (match) {
    const payload = {
      schema_version: 1,
      seq: Number(match[1]),
      temperature: Number(match[2]),
      humidity: Number(match[3]),
      power: 0,
      rssi: -127,
      uptime_s: Math.floor((Date.now() - startedAt) / 1000),
      simulated: true
    };
    publish('home/SW01/telemetry', payload, { qos: 0 }).then(() => {
      telemetryCount += 1;
      if (telemetryCount === 1) console.log(`TELEMETRY_TX source=outdoor seq=${payload.seq} simulated=true`);
      completeIfReady();
    }).catch(error => fail(`mqtt_publish_telemetry:${error.message}`));
  }
});

const watchdog = setTimeout(() => fail(`timeout acks=${seenAcks.size}/${expectedSources.size} telemetry=${telemetryCount}`), 45000);
