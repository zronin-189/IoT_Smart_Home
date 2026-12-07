'use strict';

const TIME_ZONE = 'Asia/Ho_Chi_Minh';
const TIME_PATTERN = /^(?:[01]\d|2[0-3]):[0-5]\d$/;

function validateSchedule(value) {
    if (!value || typeof value !== 'object' || Array.isArray(value)) {
        return { ok: false, error: 'Dữ liệu lịch không hợp lệ.' };
    }

    const times = {};
    for (const key of ['onTime', 'offTime']) {
        const input = value[key];
        if (input === '') {
            times[key] = '';
        } else if (typeof input === 'string' && TIME_PATTERN.test(input)) {
            times[key] = input;
        } else {
            return { ok: false, error: 'Nhập giờ theo định dạng HH:MM (00:00–23:59).' };
        }
    }

    if (times.onTime && times.onTime === times.offTime) {
        return { ok: false, error: 'Giờ bật và giờ tắt phải khác nhau.' };
    }

    return { ok: true, schedule: times };
}

function localDateTime(timestamp) {
    const parts = new Intl.DateTimeFormat('en-CA', {
        timeZone: TIME_ZONE,
        year: 'numeric', month: '2-digit', day: '2-digit',
        hour: '2-digit', minute: '2-digit', hourCycle: 'h23',
    }).formatToParts(new Date(timestamp));
    const values = Object.fromEntries(parts.map(part => [part.type, part.value]));
    return {
        date: `${values.year}-${values.month}-${values.day}`,
        time: `${values.hour}:${values.minute}`,
    };
}

function dueCommand(schedule, lastFired, timestamp) {
    const checked = validateSchedule(schedule);
    if (!checked.ok || !Number.isFinite(timestamp)) return null;

    const local = localDateTime(timestamp);
    const fired = lastFired && typeof lastFired === 'object' ? lastFired : {};
    for (const [action, time, value] of [
        ['on', checked.schedule.onTime, true],
        ['off', checked.schedule.offTime, false],
    ]) {
        if (time && time === local.time && fired[action] !== local.date) {
            return { action, value, date: local.date, time: local.time };
        }
    }
    return null;
}

module.exports = { TIME_ZONE, validateSchedule, localDateTime, dueCommand };
