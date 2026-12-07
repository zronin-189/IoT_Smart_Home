const assert = require('node:assert/strict');
const { create } = require('../ota-control');
const flows = require('../flows.json');
const byId = new Map(flows.map(node => [node.id, node]));
const outputs = [];
const messages = [];
const context = new Map();
let clock = 0;
let timeout = null;
const globals = new Map([['createOtaControl', options => create({
    ...options,
    now: () => clock,
    schedule: (callback, ms) => { timeout = { callback, ms }; return timeout; },
    cancel: handle => { if (timeout === handle) timeout = null; },
})]]);
const node = { send([cmd, ui]) {
    if (cmd) outputs.push({ ...cmd, body: JSON.parse(cmd.payload) });
    if (ui) messages.push(ui.payload);
} };
const controller = byId.get('ota-controller');
const execute = (code, msg) => Function('global', 'context', 'node', 'msg', code)(globals, context, node, msg);
const input = (topic, payload, retain = false) => execute(controller.func, { topic, payload, retain });
const click = action => input('ota/local', action);
const last = () => outputs.at(-1).body;
const report = (status, details = {}, retain = false) => input('home/SW01/ota/status',
    JSON.stringify({ request_id: last().request_id, status, ...details }), retain);
const boot = (version, retain = false) => input('home/SW01/status',
    JSON.stringify({ online: true, firmware_version: version }), retain);
const telemetry = () => execute(controller.func, {
    topic: 'home/SW01/telemetry', deviceId: 'SW01', payload: { seq: 1 },
});
const success = () => messages.some(message => message.includes('đã chạy firmware'));

execute(controller.initialize);
click('install');
assert.equal(outputs.length, 0);
click('check');
assert.equal(last().action, 'check');
assert.equal(timeout.ms, 35000);
report('available', { latest_version: '1.1.0' }, true);
click('prepare');
click('install');
assert.equal(outputs.length, 1);
report('available', { latest_version: '1.1.0', request_id: 'wrong' });
assert(timeout);
report('available', { latest_version: '1.1.0' });
assert.equal(timeout, null);
click('prepare');
clock += 30000;
click('install');
assert.equal(outputs.length, 1);
click('prepare');
click('install');
click('install');
assert.equal(outputs.length, 2);
assert.equal(last().target_version, '1.1.0');
assert.equal(outputs[1].retain, false);
assert.equal(timeout.ms, 160000);
report('downloading', { latest_version: '1.1.0', progress: 10 });
const progressCount = messages.length;
report('downloading', { latest_version: '1.1.0', progress: 5 });
assert.equal(messages.length, progressCount);
report('verifying', { latest_version: '1.1.0' });
boot('1.1.0');
telemetry();
assert(!success());
report('rebooting', { latest_version: '1.2.0' });
boot('1.1.0');
telemetry();
assert(!success());
report('rebooting', { latest_version: '1.1.0' });
boot('1.1.0', true);
telemetry();
boot('1.0.0');
telemetry();
assert(!success());
boot('1.1.0');
assert(!success());
telemetry();
assert(success());
assert.equal(timeout, null);
click('check');
timeout.callback();
assert.match(messages.at(-1), /Hết thời gian/);
click('check');
report('failed', { error: 'image_sha256' });
assert.match(messages.at(-1), /image_sha256/);
execute(controller.finalize);

assert.equal(byId.get('ota-command-out').topic, 'home/SW01/ota/cmd');
assert.equal(byId.get('ota-command-out').retain, 'false');
assert(byId.get('local-telemetry-out').links.includes('ota-telemetry-in'));
assert(byId.get('ota-telemetry-in').wires[0].includes('ota-controller'));
console.log('PASS: OTA flow confirmation, correlation, progress, timeout and live boot evidence');
