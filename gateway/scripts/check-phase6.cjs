const assert = require('node:assert/strict');
const fs = require('node:fs');
const gatewayScript = fs.readFileSync('gateway/scripts/gateway.sh', 'utf8');
assert.match(gatewayScript, /nohup node node_modules\/node-red\/red\.js/);
assert.doesNotMatch(gatewayScript, /nohup \.\/node_modules\/\.bin\/node-red/);
const flows = JSON.parse(fs.readFileSync('gateway/flows.json', 'utf8'));
const byId = id => flows.find(node => node.id === id);
const pages = flows.filter(node => node.type === 'ui-page' && node.ui === 'gateway-dashboard')
    .sort((a, b) => a.order - b.order);
assert.deepEqual(pages.filter(page => page.order <= 4).map(page => page.name), ['Tổng quan', 'Thiết bị', 'OTA', 'Hệ thống']);
assert.equal(pages.find(page => page.id === 'r0-iot-page')?.name, 'Topology (MOCK)');
assert.equal(byId('telemetry-page').path, '/devices');
assert.equal(byId('ota-group').page, 'ota-page');
for (const group of flows.filter(node => node.type === 'ui-group' && node.page)) {
    assert.equal(group.width, '12', `Dashboard group ${group.id} should use full width`);
}
assert.deepEqual(['switch-on', 'switch-off'].map(id => byId(id).width), [6, 6]);
assert.deepEqual(['ota-ui-check', 'ota-ui-prepare', 'ota-ui-install'].map(id => byId(id).width), [4, 4, 4]);
for (const id of ['switch-on', 'switch-off', 'ota-ui-check', 'ota-ui-prepare', 'ota-ui-install', 'scene-off-all']) {
    assert.equal(byId(id).icon, '', `${id} should define an empty icon to satisfy Dashboard's render component`);
    assert.equal(byId(id).iconPosition, 'left');
}
assert.deepEqual(byId('local-telemetry-in').wires[0], ['telemetry-display-format', 'temperature-chart']);
assert.equal(byId('telemetry-display-format').wires[0][0], 'telemetry-summary');
assert.equal(byId('telemetry-summary').format, '{{msg.payload}}');
for (const id of ['overview-device-count', 'overview-system-status', 'system-gateway-status', 'system-cloud-status', 'command-event-display']) {
    assert(byId(id), `missing Dashboard widget ${id}`);
}

const router = byId('thingsboard-publish');
assert.equal(router.outputs, 8);
assert.equal(router.wires[3][0], 'overview-device-count');
assert.equal(router.wires[4][0], 'overview-system-status');
assert.equal(router.wires[5][0], 'system-gateway-status');
assert.equal(router.wires[6][0], 'system-cloud-status');
assert.equal(router.wires[7][0], 'command-event-out');

const messages = [];
const context = new Map();
const flowContext = new Map();
const flow = {
    get: key => flowContext.get(key),
    set: (key, value) => flowContext.set(key, value),
};
const cloudStatuses = [];
const devices = new Map(['SW01', 'SW02'].map(id => [id, { type: 'switch' }]));
const globals = new Map([
    ['deviceRegistry', devices],
    ['createSwitchControl', ({ deviceId }) => ({
        command() {}, receive() {}, disconnected() {}, close() {},
        deviceId,
    })],
    ['startThingsBoard', status => {
        cloudStatuses.push(status);
        return { close() {}, presence() {}, report() {}, send() {} };
    }],
]);
const node = { send: outputs => messages.push(outputs), status() {}, log() {} };
const run = (code, msg) => Function('global', 'context', 'flow', 'node', 'setInterval', 'msg', code)(
    globals, context, flow, node, () => 1, msg,
);
run(router.initialize);
const last = () => messages.at(-1);
assert.match(last()[3].payload, /^0\/2 thiết bị online$/);
assert.match(last()[6].payload, /^Đang khởi động$/);

cloudStatuses[0]('online');
assert.match(last()[6].payload, /^Đã kết nối$/);
run(router.func, { status: { source: { id: 'control-status-in' }, fill: 'green' } });
assert.match(last()[4].payload, /MQTT LAN: Đã kết nối/);
const sample = { topic: 'home/SW01/telemetry', deviceId: 'SW01', payload: { seq: 1 } };
run(router.func, sample);
assert.match(last()[3].payload, /^1\/2 thiết bị online$/);

const formatter = byId('telemetry-display-format');
const formatted = run(formatter.func, {
    deviceId: 'SW01',
    payload: { seq: 7, temperature: 28.5, humidity: 62, power: 14.2, rssi: -52 },
});
assert.equal(formatted.payload, 'SW01 · #7 · 28.5 °C · 62 % · 14.2 W · -52 dBm');
assert.equal(run(formatter.func, { deviceId: 'SW01', payload: { seq: 7 } }), null);

run(router.func, { topic: 'home/SW01/status', payload: '{"online":false}' });
assert.match(last()[3].payload, /^0\/2 thiết bị online$/);
cloudStatuses[0]('offline');
assert.match(last()[6].payload, /^Mất kết nối$/);
run(router.finalize);
console.log('PASS: Dashboard navigation, pages, device count and live gateway/cloud status');
