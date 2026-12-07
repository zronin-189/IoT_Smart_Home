const assert = require('node:assert/strict');
const fs = require('node:fs');
const { dueCommand, localDateTime, TIME_ZONE, validateSchedule } = require('../schedule-control');

assert.equal(TIME_ZONE, 'Asia/Ho_Chi_Minh');
assert.deepEqual(validateSchedule({ onTime: '07:05', offTime: '22:30' }), {
    ok: true, schedule: { onTime: '07:05', offTime: '22:30' },
});
assert.deepEqual(validateSchedule({ onTime: '', offTime: '' }), {
    ok: true, schedule: { onTime: '', offTime: '' },
});
for (const value of [
    { onTime: '7:05', offTime: '' },
    { onTime: '24:00', offTime: '' },
    { onTime: '12:60', offTime: '' },
    { onTime: '08:00', offTime: '08:00' },
    { onTime: 800, offTime: '' },
]) assert.equal(validateSchedule(value).ok, false);

// 00:05 in Ho Chi Minh is 17:05 UTC on the previous date.
const onTime = Date.UTC(2026, 11, 6, 17, 5);
assert.deepEqual(localDateTime(onTime), { date: '2026-12-07', time: '00:05' });
const schedule = { onTime: '00:05', offTime: '23:55' };
assert.deepEqual(dueCommand(schedule, {}, onTime), {
    action: 'on', value: true, date: '2026-12-07', time: '00:05',
});
assert.equal(dueCommand(schedule, { on: '2026-12-07' }, onTime), null);
assert.equal(dueCommand(schedule, {}, onTime + 60_000), null);

const midnight = Date.UTC(2026, 11, 7, 17, 0);
assert.deepEqual(localDateTime(midnight), { date: '2026-12-08', time: '00:00' });
const offTime = Date.UTC(2026, 11, 7, 16, 55);
assert.deepEqual(dueCommand(schedule, {}, offTime), {
    action: 'off', value: false, date: '2026-12-07', time: '23:55',
});
assert.equal(dueCommand({ onTime: 'bad', offTime: '' }, {}, onTime), null);
assert.equal(dueCommand(schedule, {}, Number.NaN), null);

const flow = JSON.parse(fs.readFileSync('gateway/flows.json', 'utf8'));
const byId = id => flow.find(node => node.id === id);
assert(byId('schedule-form'));
assert(byId('schedule-controller'));
assert(byId('schedule-tick'));
assert.deepEqual(byId('schedule-controller').wires[0], ['control-intent-out']);
assert.deepEqual(byId('schedule-controller').wires[1], ['schedule-status']);
assert.deepEqual(byId('schedule-controller').wires[2], ['schedule-form']);
const settings = fs.readFileSync('gateway/settings.js.example', 'utf8');
assert.match(settings, /default: 'memoryOnly'/);
assert.match(settings, /file: \{ module: 'localfilesystem' \}/);
assert.doesNotMatch(settings, /adminAuth|httpNodeAuth|ioMiddleware/);
const startupScript = fs.readFileSync('gateway/scripts/gateway.sh', 'utf8');
assert.match(startupScript, /TZ=Asia\/Ho_Chi_Minh nohup node node_modules\/node-red\/red\.js/);

const memory = new Map();
const fileStore = new Map();
const makeContext = () => ({
    get: (key, store) => (store === 'file' ? fileStore : memory).get(key),
    set: (key, value, store) => (store === 'file' ? fileStore : memory).set(key, JSON.parse(JSON.stringify(value))),
});
let now = onTime;
const fakeDate = { now: () => now };
const runController = msg => Function('global', 'context', 'Date', 'msg', byId('schedule-controller').func)(
    { get: key => key === 'scheduleControl' ? require('../schedule-control') : undefined },
    makeContext(), fakeDate, msg,
);
assert.equal(runController({ topic: 'schedule/save', payload: { onTime: '99:00', offTime: '' } })[1].payload,
    'Nhập giờ theo định dạng HH:MM (00:00–23:59).');
const saved = runController({ topic: 'schedule/save', payload: { onTime: '00:05', offTime: '' } });
assert.match(saved[1].payload, /Bật 00:05/);
assert.deepEqual(fileStore.get('dailySchedule').schedule, { onTime: '00:05', offTime: '' });
const firstTick = runController({ topic: 'schedule/tick' });
assert.deepEqual(firstTick[0], { topic: 'control/schedule', payload: true });
assert.deepEqual(fileStore.get('dailySchedule').lastFired, { on: '2026-12-07' });
assert.equal(runController({ topic: 'schedule/tick' })[0], null);
memory.clear();
const afterRestart = runController({ topic: 'schedule/tick' });
assert.equal(afterRestart[0], null);
assert.deepEqual(afterRestart[2].payload, { onTime: '00:05', offTime: '' });
now += 86_400_000;
assert.equal(runController({ topic: 'schedule/tick' })[0].payload, true);

console.log('PASS: schedule validation, Asia/Ho_Chi_Minh time, once-per-day guard and Node-RED wiring');
