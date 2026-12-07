const { randomUUID } = require('node:crypto');

const COMMAND = 'home/SW01/ota/cmd';
const RESULT = 'home/SW01/ota/status';
const STATUS = 'home/SW01/status';
const TELEMETRY = 'home/SW01/telemetry';
const VERSION = /^(?:0|[1-9]\d{0,4})(?:\.(?:0|[1-9]\d{0,4})){2}$/;
const CHECK_MS = 35000;
const INSTALL_MS = 160000;
const CONFIRM_MS = 30000;

function create({ publish, display, now = Date.now, schedule = setTimeout, cancel = clearTimeout }) {
    let pending;
    let available;
    let confirmation;
    let timer;

    function finish(message) {
        cancel(timer);
        timer = undefined;
        pending = undefined;
        display(message);
    }

    function send(action, target) {
        const id = randomUUID();
        pending = { id, action, target, stage: 'sent', progress: -1, bootSeen: false };
        timer = schedule(() => finish('Hết thời gian chờ phản hồi OTA.'), action === 'check' ? CHECK_MS : INSTALL_MS);
        const request = { request_id: id, action };
        if (target) request.target_version = target;
        publish({ topic: COMMAND, payload: JSON.stringify(request), qos: 1, retain: false });
        display(action === 'check' ? 'Đang kiểm tra bản cập nhật SW01…' : `Đã gửi yêu cầu cài ${target}…`);
    }

    function intent(action) {
        if (pending) return;
        if (action === 'check') {
            available = confirmation = undefined;
            send('check');
        } else if (action === 'prepare' && available) {
            confirmation = { version: available, expires: now() + CONFIRM_MS };
            display(`Cài firmware ${available} cho SW01? Bấm Xác nhận cài trong 30 giây.`);
        } else if (action === 'install') {
            if (!confirmation || confirmation.version !== available || confirmation.expires <= now()) {
                confirmation = undefined;
                return display('Hãy kiểm tra phiên bản và bấm Chuẩn bị cài trước.');
            }
            const target = confirmation.version;
            available = confirmation = undefined;
            send('install', target);
        }
    }

    function receiveResult(data) {
        if (data?.request_id !== pending.id) return;
        if (data.status === 'failed') {
            const code = typeof data.error === 'string' && /^[a-z0-9_]{1,64}$/.test(data.error)
                ? data.error : 'unknown';
            return finish(`OTA thất bại (${code}).`);
        }
        if (pending.action === 'check') {
            if (data.status === 'up_to_date') return finish('SW01 đang dùng firmware mới nhất.');
            if (data.status === 'available' && typeof data.latest_version === 'string' && VERSION.test(data.latest_version)) {
                available = data.latest_version;
                return finish(`Có firmware ${available} cho SW01.`);
            }
            return;
        }
        if (data.latest_version !== pending.target) return;
        if (data.status === 'downloading' && ['sent', 'downloading'].includes(pending.stage) &&
            Number.isInteger(data.progress) && data.progress >= 0 && data.progress < 100 &&
            data.progress > pending.progress) {
            pending.stage = 'downloading';
            pending.progress = data.progress;
            return display(`Đang tải ${pending.target} · ${data.progress}%`);
        }
        if (data.status === 'verifying' && ['sent', 'downloading'].includes(pending.stage)) {
            pending.stage = 'verifying';
            return display(`Đang xác minh firmware ${pending.target}…`);
        }
        if (data.status === 'rebooting' && pending.stage !== 'rebooting') {
            pending.stage = 'rebooting';
            return display(`Đang chờ SW01 khởi động vào ${pending.target}…`);
        }
    }

    function receive(msg) {
        if (!pending || msg.retain) return;
        if (msg.topic === TELEMETRY) {
            if (pending.bootSeen && msg.deviceId === 'SW01') finish(`SW01 đã chạy firmware ${pending.target} và gửi telemetry.`);
            return;
        }
        if ((msg.topic !== RESULT && msg.topic !== STATUS) ||
            typeof msg.payload !== 'string' || msg.payload.length > 512) return;
        let data;
        try { data = JSON.parse(msg.payload); } catch { return; }
        if (msg.topic === RESULT) return receiveResult(data);
        if (pending.stage !== 'rebooting' || typeof data?.online !== 'boolean') return;
        pending.bootSeen = data.online && data.firmware_version === pending.target;
    }

    return { intent, receive, close() { cancel(timer); } };
}

module.exports = { create };
