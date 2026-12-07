const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const flows = require('../flows.json');

const byId = id => flows.find(node => node.id === id);
const deferred = () => {
    let resolve;
    const promise = new Promise(done => { resolve = done; });
    return { promise, resolve };
};

function makeHarness({ controls, deviceIds }) {
    const messages = [];
    const contextMap = new Map();
    const sandboxControls = vm.runInNewContext('new Map()');
    for (const [deviceId, control] of controls) sandboxControls.set(deviceId, control);
    const flowMap = new Map([['switchControls', sandboxControls]]);
    const globalValues = new Map([['deviceRegistry', new Map(deviceIds.map(id => [id, {}]))]]);
    const context = {
        get: key => contextMap.get(key),
        set: (key, value) => contextMap.set(key, value),
    };
    const flow = { get: key => flowMap.get(key) };
    const global = { get: key => globalValues.get(key) };
    const node = { send: outputs => messages.push(outputs) };
    const run = () => Function('global', 'flow', 'context', 'node', 'msg', byId('scene-controller').func)(
        global, flow, context, node, { topic: 'scene/run', payload: 'off_all' },
    );
    return { contextMap, foreignControls: sandboxControls, messages, run };
}

async function main() {
    const calls = [];
    const firstStarted = deferred();
    const secondStarted = deferred();
    const finalSummary = deferred();
    let finishFirst;
    let finishSecond;
    let inFlight = 0;
    let maxInFlight = 0;
    const controls = new Map([
        ['SW01', { command(value, source, reply) {
            calls.push(['SW01', value, source]);
            inFlight += 1;
            maxInFlight = Math.max(maxInFlight, inFlight);
            finishFirst = result => { inFlight -= 1; reply(result); };
            firstStarted.resolve();
        } }],
        ['SW02', { command(value, source, reply) {
            calls.push(['SW02', value, source]);
            inFlight += 1;
            maxInFlight = Math.max(maxInFlight, inFlight);
            finishSecond = result => { inFlight -= 1; reply(result); };
            secondStarted.resolve();
        } }],
    ]);
    const harness = makeHarness({ controls, deviceIds: ['SW02', 'SW01'] });
    assert.equal(harness.foreignControls instanceof Map, false);
    const observeSummary = outputs => {
        const payload = outputs?.[1]?.payload;
        if (payload === 'Tắt tất cả — SW01: thành công; SW02: thất bại (offline).') finalSummary.resolve(payload);
    };
    harness.messages.push = function (...items) {
        for (const outputs of items) observeSummary(outputs);
        return Array.prototype.push.apply(this, items);
    };

    assert.equal(harness.run(), null);
    await firstStarted.promise;
    assert.deepEqual(calls, [['SW01', false, 'local_scene']]);
    harness.run();
    assert(harness.messages.some(outputs => outputs?.[1]?.payload === 'Scene đang chạy; yêu cầu mới bị từ chối.'));
    finishFirst({ success: true, switch_state: false });
    await secondStarted.promise;
    assert.deepEqual(calls.map(([id]) => id), ['SW01', 'SW02']);
    finishSecond({ success: false, error: 'offline' });
    await finalSummary.promise;
    assert.equal(maxInFlight, 1);
    assert(harness.messages.some(outputs => outputs?.[1]?.payload === 'Tắt tất cả — SW01: thành công.'));
    assert(harness.messages.some(outputs => outputs?.[1]?.payload === 'Tắt tất cả — SW02: thất bại (offline).'));
    assert.equal(harness.contextMap.get('sceneRunning'), false);

    const continuation = [];
    const secondResult = deferred();
    const resilient = makeHarness({
        deviceIds: ['SW01', 'SW02'],
        controls: new Map([
            ['SW01', { command() { continuation.push('SW01'); throw new Error('simulated failure'); } }],
            ['SW02', { command(_value, _source, reply) { continuation.push('SW02'); reply({ success: true }); } }],
        ]),
    });
    const originalPush = resilient.messages.push.bind(resilient.messages);
    resilient.messages.push = (...items) => {
        for (const outputs of items) {
            if (outputs?.[1]?.payload === 'Tắt tất cả — SW01: thất bại (lỗi lệnh); SW02: thành công.') secondResult.resolve();
        }
        return originalPush(...items);
    };
    resilient.run();
    await secondResult.promise;
    assert.deepEqual(continuation, ['SW01', 'SW02']);

    const noDevices = makeHarness({ deviceIds: [], controls: new Map() });
    noDevices.run();
    assert(noDevices.messages.some(outputs => outputs?.[1]?.payload === 'Tắt tất cả: không có thiết bị đã đăng ký.'));

    const sceneButton = byId('scene-off-all');
    const sceneRunner = byId('scene-controller');
    const router = byId('thingsboard-publish');
    assert.equal(sceneButton.topic, 'scene/run');
    assert.equal(sceneButton.payload, 'off_all');
    assert.deepEqual(sceneButton.wires[0], ['scene-run-out']);
    assert.equal(byId('scene-group').page, 'telemetry-page');
    assert.deepEqual(byId('scene-run-in').wires[0], ['scene-controller']);
    assert.deepEqual(byId('scene-result-in').wires[0], ['scene-status']);
    assert.deepEqual(sceneRunner.wires[1], ['scene-result-out']);
    assert.match(sceneRunner.func, /flow\.get\('switchControls'\)/);
    assert.match(sceneRunner.func, /typeof controls\.get !== 'function'/);
    assert.match(router.initialize, /flow\.set\('switchControls', controls\)/);
    assert.match(router.finalize, /flow\.set\('switchControls', null\)/);
    assert.doesNotMatch(sceneRunner.func, /thingsboard|cloud/i);
    assert.doesNotMatch(fs.readFileSync('gateway/settings.js.example', 'utf8'), /createSceneControl/);

    console.log('PASS: live Function logic serializes commands, reports each device, continues failures, and rejects overlap');
}

main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
