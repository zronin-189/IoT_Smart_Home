const assert = require('node:assert/strict');
const fixtures = require('../r0-iot-fixtures');
const { createMock } = require('../r0-iot-mock');
const tb = require('../thingsboard-multi');

const mock = createMock(fixtures);
const entities = [...mock.registry.values()].map(node => tb.connect(node));
assert.equal(entities.length, 4);
assert.equal(new Set(entities.map(entity => entity.payload.device)).size, 4);
assert.equal(mock.clients.size, 3);

const child = mock.registry.get('NODE04');
const attrs = tb.attributes(child, child.roomId);
assert.equal(attrs.topic, 'v1/gateway/attributes');
assert.equal(attrs.payload.NODE04.device_type, 'mixed_board');
assert.equal(attrs.payload.NODE04.connection_type, 'indirect');
assert.equal(attrs.payload.NODE04.parent_id, 'NODE02');
assert.deepEqual(attrs.payload.NODE04.capabilities.switches.map(channel => channel.id), ['SW01', 'SW02']);

const sample = { schema_version: '1.1', boot_id: 'boot-c1', seq: 7, simulated: true, sensors: {
    HUM01: { value: 52.25, quality: 'valid' },
} };
assert.deepEqual(tb.telemetry(child, 1700000000000, sample), {
    ok: true, topic: 'v1/gateway/telemetry', payload: { NODE04: [{ ts: 1700000000000, values: { HUM01_quality: 'valid', HUM01_value: 52.25 } }] },
});
const invalidSample = { ...sample, sensors: { HUM01: { value: null, quality: 'invalid' } } };
assert.deepEqual(tb.telemetry(child, 1700000001000, invalidSample), {
    ok: true, topic: 'v1/gateway/telemetry', payload: { NODE04: [{ ts: 1700000001000, values: { HUM01_quality: 'invalid' } }] },
});
assert.equal(tb.telemetry(child, 1, { ...sample, sensors: { UNKNOWN: { value: 5, quality: 'valid' } } }).ok, false);
assert.deepEqual(tb.stateTelemetry(child, 1700000002000, {
    schema_version: '1.1', boot_id: 'boot-c1', state_seq: 2, switches: { SW01: false, SW02: true },
}), { ok: true, topic: 'v1/gateway/telemetry', payload: { NODE04: [{ ts: 1700000002000, values: { SW01_state: false, SW02_state: true } }] } });

const rpc = tb.rpcCommand(child, { device: 'NODE04', data: { id: 37, method: 'setSwitch', params: { channel_id: 'SW02', value: true } } });
assert.equal(rpc.ok, true);
const sent = mock.command(rpc.deviceId, rpc.payload);
assert.equal(sent.dispatch.parentId, 'NODE02');
const ack = mock.acknowledge(rpc.deviceId, sent.dispatch.parentId, {
    schema_version: '1.1', request_id: rpc.payload.request_id, channel_id: 'SW02', success: true, switch_state: true,
});
assert.equal(ack.ok, true);
assert.deepEqual(tb.rpcResponse(rpc.deviceId, rpc.rpcId, { success: true, channel_id: 'SW02', switch_state: true }), {
    topic: 'v1/gateway/rpc', payload: { device: 'NODE04', id: 37, data: { success: true, channel_id: 'SW02', switch_state: true } },
});
assert.equal(tb.rpcCommand(child, { device: 'NODE04', data: { id: 38, method: 'setSwitch', params: { channel_id: 'UNKNOWN', value: true } } }).ok, false);
assert.equal(tb.rpcCommand(child, { device: 'NODE02', data: { id: 39, method: 'setSwitch', params: { channel_id: 'SW02', value: true } } }).ok, false);
console.log('PASS: mock ThingsBoard Gateway entities, capability attributes, per-channel telemetry/state and child RPC correlation');
