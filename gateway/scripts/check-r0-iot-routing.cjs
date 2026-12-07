const assert = require('node:assert/strict');
const { createMock } = require('../r0-iot-mock');
const { authorize } = require('../r0-iot-acl');

const mock = createMock();
const unknownPresenceFixtures = structuredClone(require('../r0-iot-fixtures'));
delete unknownPresenceFixtures[0].info.channel_presence;
const unknownPresenceMock = createMock(unknownPresenceFixtures);
const unknownPresenceSlot = unknownPresenceMock.snapshot().rooms.flatMap(room => room.nodes)
    .find(node => node.id === 'NODE01').channels.find(channel => channel.id === 'SW01');
assert.equal(unknownPresenceSlot.presenceStatus, 'unknown');
assert.equal(unknownPresenceMock.command('NODE01', {
    schema_version: '1.1', request_id: 'rpc-unknown-presence', action: 'set_switch', channel_id: 'SW01', value: true,
}).error, 'channel_unavailable');
assert.equal(mock.registry.size, 4);
assert.equal(mock.clients.size, 3);
assert.deepEqual([...mock.clients.keys()], ['NODE01', 'NODE02', 'NODE03']);
assert.equal(mock.registry.get('NODE04').info.parent_id, 'NODE02');
assert.equal(authorize('NODE01', 'publish', 'home/NODE01/telemetry', mock.registry), true);
assert.equal(authorize('NODE01', 'publish', 'home/NODE04/telemetry', mock.registry), false);
assert.equal(authorize('NODE01', 'subscribe', 'home/NODE02/cmd', mock.registry), false);
assert.equal(authorize('NODE02', 'publish', 'home/NODE04/telemetry', mock.registry), true);
assert.equal(authorize('NODE02', 'subscribe', 'home/NODE04/cmd', mock.registry), true);
assert.equal(authorize('NODE02', 'subscribe', 'home/NODE04/ota/cmd', mock.registry), false);
assert.equal(authorize('NODE03', 'publish', 'home/NODE04/telemetry', mock.registry), false);
assert.equal(authorize('gateway', 'publish', 'home/NODE04/cmd', mock.registry), true);
assert.equal(authorize('gateway', 'subscribe', 'home/NODE04/ack', mock.registry), true);
assert.equal(authorize('gateway', 'publish', 'home/NODE01/ota/cmd', mock.registry), true);
assert.equal(authorize('gateway', 'publish', 'home/NODE04/ota/cmd', mock.registry), false);
assert.equal(authorize('gateway', 'publish', 'home/NODE04/telemetry', mock.registry), false);
assert.equal(authorize('NODE01', 'publish', 'home/UNKNOWN/telemetry', mock.registry), false);
assert.equal(mock.snapshot().totals.nodes, 4);
assert.equal(mock.snapshot().totals.direct, 3);
assert.equal(mock.snapshot().totals.child, 1);
assert.equal(mock.snapshot().totals.mqttClients, 3);
assert.equal(mock.snapshot().rooms.find(room => room.id === 'MOCK_ROOM_B').nodes[0].channels.some(channel => channel.kind === 'switch'), false);

const childInfo = mock.publish('NODE02', 'home/NODE04/info', mock.registry.get('NODE04').info);
assert.deepEqual(childInfo, { ok: true, logicalDeviceId: 'NODE04' });
const child = mock.snapshot().rooms.flatMap(room => room.nodes).find(node => node.id === 'NODE04');
const unpluggedSlot = child.channels.find(channel => channel.id === 'SW01');
assert.equal(unpluggedSlot.presenceStatus, 'unplugged');
assert.equal(unpluggedSlot.present, false);
assert.equal(mock.command('NODE04', {
    schema_version: '1.1', request_id: 'rpc-unplugged', action: 'set_switch', channel_id: 'SW01', value: true,
}).error, 'channel_unavailable');
assert.equal(mock.publish('NODE02', 'home/NODE04/info', {
    ...mock.registry.get('NODE04').info,
    channel_presence: { SW01: { present: true, detected_kind: 'relay' } },
}).ok, true);
const mismatchSlot = mock.snapshot().rooms.flatMap(room => room.nodes).find(node => node.id === 'NODE04').channels.find(channel => channel.id === 'SW01');
assert.equal(mismatchSlot.presenceStatus, 'type_mismatch');
assert.equal(mock.command('NODE04', {
    schema_version: '1.1', request_id: 'rpc-mismatch', action: 'set_switch', channel_id: 'SW01', value: true,
}).error, 'channel_unavailable');
assert.equal(mock.publish('NODE02', 'home/NODE04/info', {
    ...mock.registry.get('NODE04').info,
    channel_presence: { SW01: { present: true, detected_kind: 'switch' } },
}).ok, true);
const repluggedSlot = mock.snapshot().rooms.flatMap(room => room.nodes).find(node => node.id === 'NODE04').channels.find(channel => channel.id === 'SW01');
assert.equal(repluggedSlot.presenceStatus, 'connected');
assert.equal(mock.command('NODE04', {
    schema_version: '1.1', request_id: 'rpc-replugged', action: 'set_switch', channel_id: 'SW01', value: true,
}).ok, true);
assert.equal(mock.acknowledge('NODE04', 'NODE02', {
    schema_version: '1.1', request_id: 'rpc-replugged', channel_id: 'SW01', success: true, switch_state: true,
}).ok, true);
assert.equal(mock.publish('NODE02', 'home/NODE04/info', { ...mock.registry.get('NODE04').info, firmware_version: 'mock-0.2' }).ok, true);
assert.equal(mock.registry.get('NODE04').info.firmware_version, 'mock-0.2');
assert.equal(mock.publish('NODE02', 'home/NODE04/info', {
    ...mock.registry.get('NODE04').info,
    capabilities: { ...mock.registry.get('NODE04').info.capabilities, switches: [{ id: 'UNAPPROVED', name: 'New switch' }] },
    channel_presence: {},
}).error, 'capability_change_requires_approval');
assert.equal(mock.registry.get('NODE04').info.capabilities.switches[0].id, 'SW01');
const childSample = { schema_version: '1.1', boot_id: 'boot-c1', seq: 5, simulated: true, sensors: { HUM01: { value: 55, quality: 'valid' } } };
assert.equal(mock.publish('NODE02', 'home/NODE04/telemetry', childSample).ok, true);
assert.equal(mock.publish('NODE02', 'home/NODE04/telemetry', { ...childSample, sensors: { UNKNOWN: { value: 4, quality: 'valid' } } }).error, 'unknown_or_invalid_sensor');
assert.equal(mock.events.at(-1).topic, 'home/NODE04/telemetry');
assert.equal(mock.events.at(-1).logicalDeviceId, 'NODE04');
assert.deepEqual(mock.events.at(-1).payload, childSample);
assert.equal(mock.publish('NODE01', 'home/NODE04/telemetry', childSample).error, 'identity_route_mismatch');
assert.equal(mock.publish('NODE04', 'home/NODE04/telemetry', childSample).error, 'identity_route_mismatch');
assert.equal(mock.publish('NODE02', 'home/UNKNOWN/telemetry', childSample).ok, false);
assert.equal(mock.publish('NODE02', 'home/NODE04/state', { schema_version: '1.1', boot_id: 'boot-c1', state_seq: 8, switches: { UNKNOWN: true } }).error, 'unknown_or_invalid_switch_state');
assert.equal(mock.publish('NODE02', 'home/NODE04/ack', { schema_version: '1.1', request_id: 'unsolicited', channel_id: 'SW01', success: true, switch_state: true }).error, 'unmatched_ack');

const childCommand = { schema_version: '1.1', request_id: 'rpc-1', action: 'set_switch', channel_id: 'SW02', value: true, source: 'thingsboard_rpc' };
const dispatch = mock.command('NODE04', childCommand);
assert.equal(dispatch.ok, true);
assert.equal(dispatch.dispatch.parentId, 'NODE02');
assert.equal(dispatch.dispatch.mqttClientId, 'mock-NODE02');
assert.equal(dispatch.dispatch.logicalDeviceId, 'NODE04');
assert.equal(mock.acknowledge('NODE04', 'NODE02', { schema_version: '1.1', request_id: 'rpc-1', channel_id: 'SW02', success: true, switch_state: true }).ok, true);
assert.equal(mock.events.at(-1).logicalDeviceId, 'NODE04');
assert.equal(mock.events.at(-1).payload.request_id, 'rpc-1');
assert.equal(mock.snapshot().rooms.flatMap(room => room.nodes).find(node => node.id === 'NODE04').channels.find(channel => channel.id === 'SW02').state, true);

mock.setChildLinkOnline('NODE04', false);
assert.equal(mock.status('NODE02'), 'online');
assert.equal(mock.status('NODE04'), 'unreachable');
assert.equal(mock.command('NODE04', { ...childCommand, request_id: 'rpc-2' }).error, 'unreachable');
assert.equal(mock.events.filter(event => event.direction === 'ack' && event.payload.request_id === 'rpc-2').length, 0);
assert.equal(mock.command('NODE01', { schema_version: '1.1', request_id: 'rpc-3', action: 'set_switch', channel_id: 'SW01', value: false }).ok, true);

mock.setChildLinkOnline('NODE04', true);
mock.setMqttOnline('NODE02', false);
assert.equal(mock.status('NODE04'), 'unreachable');
assert.equal(mock.command('NODE04', { ...childCommand, request_id: 'rpc-4' }).error, 'unreachable');
assert.equal(mock.status('NODE01'), 'online');
assert.equal(mock.status('NODE03'), 'online');
assert.equal(mock.clients.size, 3);

assert.throws(() => createMock([
    { info: { ...mock.registry.get('NODE04').info, parent_id: 'UNKNOWN' } },
]), /invalid_parent_mapping/);
console.log('PASS: four logical devices over three MQTT clients; child identity/routing/ACK, plug-unplug slot retention, and parent/child fault isolation');
