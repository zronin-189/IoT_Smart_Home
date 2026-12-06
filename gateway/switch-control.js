const { randomUUID } = require('node:crypto');

const DEVICE = 'SW01';
const PREFIX = `home/${DEVICE}/`;
const TIMEOUT_MS = 3000;

function create({ publish, display, report, log }) {
    let pending;
    let state;
    let online = false;
    let status = 'offline';

    function refresh() {
        display({ online, status, switch_state: online ? state : undefined });
    }

    function settle(result, nextStatus) {
        const command = pending;
        pending = undefined;
        clearTimeout(command.timer);
        status = nextStatus;
        refresh();
        const elapsed = Math.round(performance.now() - command.started);
        log(`${command.source} ${command.id} ${nextStatus} ${elapsed}ms`);
        command.reply(result);
    }

    function setOnline(value) {
        online = value;
        if (!online) {
            state = undefined;
            report(undefined);
            if (pending) return settle({ success: false, error: 'offline' }, 'offline');
        } else if (state !== undefined) {
            report(state);
        }
        status = pending ? 'pending' : online && state !== undefined ? 'confirmed' : 'offline';
        refresh();
    }

    refresh();
    return {
        command(value, source, reply = () => {}) {
            if (typeof value !== 'boolean') return reply({ success: false, error: 'invalid_command' });
            if (!online || state === undefined) return reply({ success: false, error: 'offline' });
            if (pending) return reply({ success: false, error: 'busy' });
            const id = randomUUID();
            pending = {
                id, value, source, reply, started: performance.now(),
                timer: setTimeout(() => settle({ success: false, error: 'timeout' }, 'timeout'), TIMEOUT_MS),
            };
            status = 'pending';
            refresh();
            publish({
                topic: PREFIX + 'cmd',
                payload: JSON.stringify({ request_id: id, action: 'set_switch', value, source }),
            });
        },
        receive({ topic, payload, retain }) {
            if (typeof payload !== 'string' || payload.length > 512) return;
            let data;
            try {
                data = JSON.parse(payload);
            } catch {
                return;
            }
            if (!data || typeof data !== 'object') return;
            if (topic === PREFIX + 'status' && typeof data.online === 'boolean') {
                setOnline(data.online);
            } else if (topic === PREFIX + 'state' && typeof data.switch_state === 'boolean') {
                state = data.switch_state;
                if (online) {
                    report(state);
                    if (status === 'offline') status = 'confirmed';
                    refresh();
                }
            } else if (topic === PREFIX + 'ack' && !retain && pending && data.request_id === pending.id) {
                if (data.success === true && data.switch_state === pending.value) {
                    state = data.switch_state;
                    report(state);
                    settle({ success: true, switch_state: state }, 'confirmed');
                } else if (data.success === false) {
                    settle({ success: false, error: 'rejected' }, 'rejected');
                }
            }
        },
        disconnected() {
            setOnline(false);
        },
        close() {
            clearTimeout(pending?.timer);
            pending = undefined;
        },
    };
}

module.exports = { DEVICE, create };
