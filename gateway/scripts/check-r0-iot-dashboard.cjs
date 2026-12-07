const assert = require('node:assert/strict');
const fs = require('node:fs');
const { createMock } = require('../r0-iot-mock');

const flows = JSON.parse(fs.readFileSync('gateway/flows.json', 'utf8'));
const byId = id => flows.find(node => node.id === id);
const page = byId('r0-iot-page');
const group = byId('r0-iot-group');
const widget = byId('r0-iot-template');
const router = byId('r0-iot-mock-router');
assert(page && group && widget && router);
assert.equal(page.name, 'Topology (MOCK)');
assert.equal(group.page, page.id);
assert.equal(widget.group, group.id);
assert.equal(widget.templateScope, 'local');
assert.match(widget.format, /MOCK FIXTURE/);
assert.match(widget.format, /v-for="room in/);
assert.match(widget.format, /v-for="node in room\.nodes/);
assert.match(widget.format, /v-for="channel in node\.channels/);
assert.match(widget.format, /channel\.presenceStatus/);
assert.match(widget.format, /channel\.detectedKind/);
assert.match(widget.format, /presenceStatus !== 'connected'/);
assert.match(widget.format, /presenceStatus === 'connected' \? \(channel\.state \? 'ON' : 'OFF'\) : 'unknown'/);
assert.match(widget.format, /r0-iot-command/);
assert.deepEqual(widget.wires, [[router.id]]);
assert.deepEqual(router.wires, [[widget.id]]);

const contextData = new Map();
const sent = [];
const context = { get: key => contextData.get(key), set: (key, value) => contextData.set(key, value) };
const global = { get: key => key === 'createR0IotMock' ? createMock : undefined };
const node = { send: message => sent.push(message) };
Function('global', 'context', 'node', router.initialize)(global, context, node);
assert.equal(sent[0].payload.totals.nodes, 4);
assert.equal(sent[0].payload.totals.mqttClients, 3);

const response = Function('global', 'context', 'msg', router.func)(global, context, {
    topic: 'r0-iot-command', payload: { deviceId: 'NODE04', channelId: 'SW02', value: true },
});
assert.equal(response.topic, 'r0-iot-snapshot');
assert.equal(response.payload.lastResult, 'NODE04/SW02 ACK simulated');
const child = response.payload.rooms.flatMap(room => room.nodes).find(nodeEntry => nodeEntry.id === 'NODE04');
assert.equal(child.channels.find(channel => channel.id === 'SW02').state, true);
const unpluggedChild = response.payload.rooms.flatMap(room => room.nodes).find(nodeEntry => nodeEntry.id === 'NODE04');
assert.equal(unpluggedChild.channels.find(channel => channel.id === 'SW01').presenceStatus, 'unplugged');

const denied = Function('global', 'context', 'msg', router.func)(global, context, {
    topic: 'r0-iot-command', payload: { deviceId: 'NODE03', channelId: 'LDR01', value: true },
});
assert.match(denied.payload.lastResult, /unknown_or_missing_switch_channel/);
console.log('PASS: hierarchical Home/Room/Node/Channel UI is wired only to MOCK registry and channel-aware ACK path');
