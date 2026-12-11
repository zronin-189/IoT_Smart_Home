#!/usr/bin/env node
'use strict';

const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '../..');
const baseUrl = process.env.NODE_RED_TEST_URL || 'http://127.0.0.1:1881';
const password = fs.readFileSync(path.join(root, 'gateway/mqtt/gateway.password'), 'utf8').trim();
const brokerConfig = fs.readFileSync(path.join(root, 'gateway/mqtt/mosquitto.conf'), 'utf8');
const brokerHost = process.env.SMART_HOME_MQTT_HOST || brokerConfig.match(/^listener\s+1883\s+(\S+)/m)?.[1];
if (!brokerHost) throw new Error('Set SMART_HOME_MQTT_HOST or configure listener 1883 in gateway/mqtt/mosquitto.conf.');
const tabId = 'espnow_mock_acceptance_tab';
const brokerId = 'espnow_mock_acceptance_broker';
const commandId = suffix => `espnow_mock_cmd_${suffix}`;
const mqttOutId = 'espnow_mock_mqtt_out';
const stamp = Date.now();

const nodes = [
  { id: tabId, type: 'tab', label: 'ESP-NOW Mock Acceptance', disabled: false, info: 'Temporary test flow: mock RPC/Node-RED commands through local MQTT and ESP-NOW.' },
  { id: brokerId, type: 'mqtt-broker', name: 'Temporary SmartHome LAN broker', broker: brokerHost, port: '1883', clientid: `nr-espnow-mock-${stamp}`, autoConnect: true, usetls: false, protocolVersion: '4', keepalive: '60', cleansession: true, autoUnsubscribe: true, birthTopic: '', birthQos: '0', birthPayload: '', closeTopic: '', closeQos: '0', closePayload: '', willTopic: '', willQos: '0', willPayload: '' },
  { id: commandId('tb_on'), type: 'inject', z: tabId, name: 'MOCK ThingsBoard RPC → Bật outdoor', props: [{ p: 'payload' }], repeat: '', crontab: '', once: true, onceDelay: '3', topic: '', payload: JSON.stringify({ request_id: `tb-mock-${stamp}`, action: 'set_switch', value: true, source: 'thingsboard_rpc_mock' }), payloadType: 'json', x: 230, y: 100, wires: [[mqttOutId]] },
  { id: commandId('nr_off'), type: 'inject', z: tabId, name: 'MOCK Node-RED → Tắt outdoor', props: [{ p: 'payload' }], repeat: '', crontab: '', once: true, onceDelay: '9', topic: '', payload: JSON.stringify({ request_id: `nr-mock-${stamp}`, action: 'set_switch', value: false, source: 'node_red_mock' }), payloadType: 'json', x: 230, y: 150, wires: [[mqttOutId]] },
  { id: mqttOutId, type: 'mqtt out', z: tabId, name: 'Mock commands → SW01', topic: 'home/SW01/cmd', qos: '1', retain: 'false', respTopic: '', contentType: '', userProps: '', correl: '', expiry: '', broker: brokerId, x: 540, y: 130, wires: [] },
  ...[['telemetry', 'Telemetry'], ['ack', 'ACK'], ['state', 'State']].flatMap(([topic, label], index) => {
    const inputId = `espnow_mock_mqtt_in_${topic}`;
    const debugId = `espnow_mock_debug_${topic}`;
    return [
      { id: inputId, type: 'mqtt in', z: tabId, name: `Outdoor ${label}`, topic: `home/SW01/${topic}`, qos: '1', datatype: 'auto-detect', broker: brokerId, nl: false, rap: true, rh: 0, inputs: 0, x: 230, y: 260 + index * 60, wires: [[debugId]] },
      { id: debugId, type: 'debug', z: tabId, name: `Outdoor ${label} received`, active: true, tosidebar: true, console: false, tostatus: false, complete: 'payload', targetType: 'msg', statusVal: '', statusType: 'auto', x: 540, y: 260 + index * 60, wires: [] }
    ];
  })
];

(async () => {
  const currentResponse = await fetch(`${baseUrl}/flows`, { headers: { 'Node-RED-API-Version': 'v2' } });
  if (!currentResponse.ok) throw new Error(`Node-RED test API GET failed: HTTP ${currentResponse.status}`);
  const current = await currentResponse.json();
  if ((current.flows || []).some(node => node.type !== 'tab')) {
    throw new Error('Refusing to replace a non-empty temporary Node-RED test runtime.');
  }
  const deployResponse = await fetch(`${baseUrl}/flows`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', 'Node-RED-API-Version': 'v2', 'Node-RED-Deployment-Type': 'full' },
    body: JSON.stringify({ rev: current.rev, flows: nodes, credentials: { [brokerId]: { user: 'gateway', password } } })
  });
  if (!deployResponse.ok) throw new Error(`Node-RED test flow deploy failed: HTTP ${deployResponse.status}`);
  console.log(`TEST_FLOW_DEPLOYED commands=2 telemetry_ack_state_subscriptions=3 tab=${tabId}`);
})().catch(error => { console.error(error.message); process.exitCode = 1; });
