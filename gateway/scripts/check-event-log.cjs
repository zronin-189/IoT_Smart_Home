const assert = require('node:assert/strict');
const fs = require('node:fs');
const { create, devices } = require('../switch-control');

const flows = JSON.parse(fs.readFileSync('gateway/flows.json', 'utf8'));
const byId = id => flows.find(node => node.id === id);
const router = byId('thingsboard-publish');
const contextValues = new Map();
const flowValues = new Map();
const output = [];
const commands = [];
const eventCounts = [];
const context = { get: key => contextValues.get(key), set: (key, value) => contextValues.set(key, value) };
const flow = { get: key => flowValues.get(key), set: (key, value) => flowValues.set(key, value) };
const globals = new Map([
    ['deviceRegistry', devices],
    ['createSwitchControl', create],
    ['startThingsBoard', () => ({ close() {}, report() {}, send() {}, presence() {} })],
]);
const node = {
    send: messages => {
        output.push(messages);
        if (messages?.[0]?.topic?.endsWith('/cmd')) commands.push(messages[0]);
    },
    status() {}, log() {},
};
const run = (code, msg) => Function('global', 'context', 'flow', 'node', 'setInterval', 'clearInterval', 'msg', code)(
    { get: key => globals.get(key), __captureEvents: length => eventCounts.push(length) }, context, flow, node, () => 1, () => {}, msg,
);

const observedInitialize = router.initialize.replace(
    'if (commandEvents.length > 50) commandEvents.length = 50;',
    'if (commandEvents.length > 50) commandEvents.length = 50; global.__captureEvents(commandEvents.length);',
);
assert.notEqual(observedInitialize, router.initialize, 'checker must observe the actual history cap');
run(observedInitialize);
const recordedText = () => output.map(messages => messages?.[7]?.payload).filter(value => typeof value === 'string');
const request = payload => run(router.func, { topic: 'control/local', payload });

// A successful controller ACK yields a request and a matching result record.
context.get('controls').get('SW01').receive({ topic: 'home/SW01/status', payload: '{"online":true}' });
context.get('controls').get('SW01').receive({ topic: 'home/SW01/state', payload: '{"switch_state":false}' });
request(false);
const command = commands.at(-1);
const requestId = JSON.parse(command.payload).request_id;
run(router.func, { topic: 'home/SW01/ack', payload: JSON.stringify({ request_id: requestId, success: true, switch_state: false }) });
let rendered = recordedText().at(-1);
assert.match(rendered, /SW01 · local_dashboard · .* · result: success/);
assert.match(rendered, new RegExp(`${requestId} · result: success`));
assert.match(rendered, new RegExp(`${requestId} · request: requested`));

// An offline device is logged as a failure with its own request ID.
context.get('controls').get('SW02').command(true, 'local_scene');
rendered = recordedText().at(-1);
assert.match(rendered, /SW02 · local_scene · .* · result: offline/);

// Each event has an ISO timestamp; the System widget shows at most 10 lines.
const lines = rendered.split('\n');
assert(lines.length <= 10);
assert(lines.every(line => /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z · SW\d\d · [^ ]+ · (?:[0-9a-f-]{36}|local-\d+-[0-9a-f]+) · (request|result): /.test(line)));

// More than 50 generated events stay capped in the implementation; only newest 10 render.
for (let i = 0; i < 26; i += 1) context.get('controls').get('SW02').command(true, 'local_scene');
rendered = recordedText().at(-1);
assert.equal(rendered.split('\n').length, 10);
assert.equal(eventCounts.at(-1), 50);
assert(eventCounts.every(length => length <= 50));
assert.match(router.initialize, /commandEvents\.slice\(0, 10\)/);

assert.equal(router.outputs, 8);
assert.deepEqual(router.wires[7], ['command-event-out']);
assert.deepEqual(byId('command-event-out').links, ['command-event-in']);
assert.deepEqual(byId('command-event-in').wires[0], ['command-event-display']);
assert.equal(byId('command-event-display').group, 'system-group');
assert.match(router.initialize, /recordCommandEvent\(\{ device_id: deviceId, source: command\.source, request_id: command\.request_id, event: 'request'/);
assert.match(router.initialize, /activeCommand\.get\(deviceId\)/);
run(router.finalize);

console.log('PASS: request/result events include timestamp, device, source and request ID; UI and history are bounded');
