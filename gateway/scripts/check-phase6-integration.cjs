const assert = require('node:assert/strict');
const { create, devices } = require('../switch-control');
const schedule = require('../schedule-control');
const flows = require('../flows.json');

const byId = id => flows.find(node => node.id === id);
const router = byId('thingsboard-publish');
const output = [];
const commands = [];
const contextMap = new Map();
const flowMap = new Map();
const context = { get: key => contextMap.get(key), set: (key, value) => contextMap.set(key, value) };
const flow = { get: key => flowMap.get(key), set: (key, value) => flowMap.set(key, value) };
let setCloudStatus;
const globals = new Map([
    ['deviceRegistry', devices],
    ['createSwitchControl', create],
    ['startThingsBoard', status => {
        setCloudStatus = status;
        return { close() {}, report() {}, send() {}, presence() {} };
    }],
]);
const node = {
    send: messages => {
        output.push(messages);
        if (messages?.[0]?.topic?.endsWith('/cmd')) commands.push(messages[0]);
    },
    status() {}, log() {},
};
const runRouter = msg => Function('global', 'context', 'flow', 'node', 'setInterval', 'clearInterval', 'msg', router.func)(
    { get: key => globals.get(key) }, context, flow, node, () => 1, () => {}, msg,
);
const acknowledge = command => {
    const data = JSON.parse(command.payload);
    const id = command.topic.split('/')[1];
    runRouter({ topic: `home/${id}/ack`, payload: JSON.stringify({ request_id: data.request_id, success: true, switch_state: data.value }) });
};
const waitForCommand = async count => {
    for (let attempt = 0; commands.length < count && attempt < 20; attempt += 1) await new Promise(resolve => setImmediate(resolve));
    assert(commands.length >= count, `expected ${count} MQTT command(s), saw ${commands.length}`);
};

async function main() {
    Function('global', 'context', 'flow', 'node', 'setInterval', 'msg', router.initialize)(
        { get: key => globals.get(key) }, context, flow, node, () => 1, undefined,
    );
    setCloudStatus('offline');
    runRouter({ status: { source: { id: 'control-status-in' }, fill: 'green' } });
    for (const id of devices.keys()) {
        runRouter({ topic: `home/${id}/status`, payload: '{"online":true}' });
        runRouter({ topic: `home/${id}/state`, payload: '{"switch_state":false}' });
    }
    assert.match(output.map(item => item?.[4]?.payload).filter(value => value?.includes('ThingsBoard: Mất kết nối')).at(-1),
        /MQTT LAN: Đã kết nối · ThingsBoard: Mất kết nối/);

    // Local dashboard command while cloud is unavailable.
    runRouter({ topic: 'control/local', payload: true });
    await waitForCommand(1);
    acknowledge(commands[0]);
    assert.match(output.map(item => item?.[7]?.payload).filter(Boolean).at(-1), /SW01 · local_dashboard .* result: success/);

    runRouter({ topic: 'control/local/SW02', payload: true });
    await waitForCommand(2);
    assert.equal(commands[1].topic, 'home/SW02/cmd');
    acknowledge(commands[1]);
    assert.match(output.map(item => item?.[7]?.payload).filter(Boolean).at(-1), /SW02 · local_dashboard .* result: success/);

    // Run the actual schedule Function Node and route its output into the router.
    const fileContext = new Map();
    const scheduleContext = {
        get: (key, store) => (store === 'file' ? fileContext : contextMap).get(key),
        set: (key, value, store) => (store === 'file' ? fileContext : contextMap).set(key, value),
    };
    const fakeDate = { now: () => Date.UTC(2026, 11, 6, 17, 5) };
    const runSchedule = msg => Function('global', 'context', 'Date', 'msg', byId('schedule-controller').func)(
        { get: key => key === 'scheduleControl' ? schedule : undefined }, scheduleContext, fakeDate, msg,
    );
    runSchedule({ topic: 'schedule/save', payload: { onTime: '00:05', offTime: '' } });
    const due = runSchedule({ topic: 'schedule/tick' });
    assert.deepEqual(due[0], { topic: 'control/schedule', payload: true });
    runRouter(due[0]);
    await waitForCommand(3);
    acknowledge(commands[2]);
    assert.match(output.map(item => item?.[7]?.payload).filter(Boolean).at(-1), /SW01 · daily_schedule .* result: success/);

    // Run the actual sequential scene Function Node with cloud still offline.
    let resolveScene;
    const sceneFinished = new Promise(resolve => { resolveScene = resolve; });
    const send = node.send;
    node.send = messages => {
        send(messages);
        if (messages?.[1]?.payload === 'Tắt tất cả — SW01: thành công; SW02: thành công.') resolveScene();
    };
    const sceneContext = new Map();
    Function('global', 'flow', 'context', 'node', 'msg', byId('scene-controller').func)(
        { get: key => globals.get(key) }, flow,
        { get: key => sceneContext.get(key), set: (key, value) => sceneContext.set(key, value) },
        node, { topic: 'scene/run', payload: 'off_all' },
    );
    await waitForCommand(4);
    acknowledge(commands[3]);
    await waitForCommand(5);
    assert.equal(JSON.parse(commands[4].payload).source, 'local_scene');
    acknowledge(commands[4]);
    await sceneFinished;
    node.send = send;

    assert.equal(context.get('cloudState'), 'offline');
    assert(commands.slice(0, 5).every(command => command.topic.startsWith('home/SW')));
    assert.deepEqual(commands.map(command => JSON.parse(command.payload).source), [
        'local_dashboard', 'local_dashboard', 'daily_schedule', 'local_scene', 'local_scene',
    ]);
    const sceneLog = output.map(item => item?.[7]?.payload).filter(Boolean).at(-1);
    assert.match(sceneLog, /SW02 · local_scene .* result: success/);
    assert.match(output.map(item => item?.[1]?.payload).filter(value => value?.includes('SW01: thành công; SW02: thành công')).at(-1),
        /SW01: thành công; SW02: thành công/);

    Function('global', 'context', 'flow', 'node', 'clearInterval', 'msg', router.finalize)(
        { get: key => globals.get(key) }, context, flow, node, () => {}, undefined,
    );
    console.log('PASS: with cloud offline and LAN/devices available, local, scheduled and sequential scene commands complete and log request/results');
}

main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
