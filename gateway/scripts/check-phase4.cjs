const assert = require('node:assert/strict');
const { EventEmitter } = require('node:events');
const { create, devices } = require('../switch-control');
const { createAdapter } = require('../thingsboard');
const flows = require('../flows.json');
const router = flows.find(node => node.id === 'thingsboard-publish');
const validator = flows.find(node => node.id === 'validate-telemetry');
const rpcTopic = 'v1/gateway/rpc';

const cloud = [];
const commands = [];
const client = Object.assign(new EventEmitter(), {
    connected: true,
    subscribe(topic, options, done) { done(null, [{ qos: 1 }]); },
    publish(topic, json, options, done) { cloud.push([topic, JSON.parse(json)]); done?.(); },
    end() {},
});
const globals = new Map([
    ['deviceRegistry', devices],
    ['createSwitchControl', create],
    ['startThingsBoard', (status, command) => createAdapter('test', status, () => client, command)],
]);
const context = new Map();
const flowContext = new Map();
const flow = {
    get: key => flowContext.get(key),
    set: (key, value) => flowContext.set(key, value),
};
const node = { send([command]) { if (command) commands.push(command); }, status() {}, log() {} };
const run = (code, msg) => Function('global', 'context', 'flow', 'node', 'msg', code)(globals, context, flow, node, msg);
const receive = (id, kind, data, retain = false) =>
    run(router.func, { topic: `home/${id}/${kind}`, payload: JSON.stringify(data), retain });
const presence = id => context.get('devices').get(id).status;
const telemetry = (id, data, retain = false) =>
    run(validator.func, { topic: `home/${id}/telemetry`, payload: JSON.stringify(data), retain });
const sample = { schema_version: 1, seq: 2, temperature: 24, humidity: 65, power: 1, uptime_s: 5, rssi: -50, simulated: true };
const rpc = device => client.emit('message', rpcTopic,
    Buffer.from(JSON.stringify({ device, data: { id: 7, method: 'setSwitch', params: true } })));
const ack = command => ({ request_id: JSON.parse(command.payload).request_id, success: true, switch_state: true });
const replies = () => cloud.filter(([topic]) => topic === rpcTopic).map(([, payload]) => payload.device);

run(router.initialize);
try {
    for (const id of ['missing', 'invalid!']) assert.equal(telemetry(id, sample), null);
    assert.equal(telemetry('SW01', { ...sample, seq: -1 }), null);
    assert.equal(telemetry('SW01', sample, true), null);
    for (const id of devices.keys()) {
        receive(id, 'state', { switch_state: false }, true);
        receive(id, 'status', { online: true }, true);
        assert.equal(presence(id), 'unknown');
        run(router.func, telemetry(id, sample));
        assert.equal(presence(id), 'online');
        rpc(id);
    }
    assert.deepEqual(commands.map(command => command.topic), ['home/SW01/cmd', 'home/SW02/cmd']);
    receive('SW01', 'ack', ack(commands[1]));
    receive('SW02', 'ack', ack(commands[1]), true);
    assert.deepEqual(replies(), []);
    receive('SW02', 'ack', ack(commands[1]));
    receive('SW01', 'ack', ack(commands[0]));
    assert.deepEqual(replies(), ['SW02', 'SW01']);
    receive('SW02', 'status', { online: false });
    assert.equal(presence('SW02'), 'offline');
    assert.equal(presence('SW01'), 'online');
    assert.deepEqual(cloud.at(-1), ['v1/gateway/disconnect', { device: 'SW02' }]);

    client.connected = false;
    client.emit('close');
    run(router.func, telemetry('SW01', sample));
    cloud.length = 0;
    client.connected = true;
    client.emit('connect');
    assert.deepEqual(cloud.map(([topic]) => topic), ['v1/gateway/connect', 'v1/gateway/telemetry']);
    assert.equal(cloud[0][1].device, 'SW01');
    assert.equal(cloud[1][1].SW01[0].values.switch_state, true);

    context.get('devices').get('SW01').lastSeen = Date.now() - 45000;
    context.get('refreshDevices')();
    assert.equal(presence('SW01'), 'stale');
    assert.deepEqual(cloud.at(-1), ['v1/gateway/disconnect', { device: 'SW01' }]);
} finally {
    run(router.finalize);
}
client.removeAllListeners();
context.clear();
cloud.length = 0;
run(router.initialize);
try {
    receive('SW01', 'state', { switch_state: true }, true);
    receive('SW01', 'status', { online: true }, true);
    assert.equal(presence('SW01'), 'unknown');
    assert.deepEqual(cloud, []);
    run(router.func, telemetry('SW01', sample));
    assert.equal(presence('SW01'), 'online');
    assert.equal(cloud[0][1].device, 'SW01');
    assert.equal(cloud[1][1].SW01[0].values.switch_state, true);
    run(router.func, { status: { source: { id: 'control-status-in' }, fill: 'red' } });
    assert.equal(presence('SW01'), 'unknown');
} finally {
    run(router.finalize);
}
console.log('PASS: validation, device isolation, LWT payload, stale, cloud reconnect, process restart and LAN loss');
