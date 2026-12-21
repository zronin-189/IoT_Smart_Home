'use strict';
const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(process.env.SMART_HOME_EVIDENCE_DIR || path.join(__dirname, 'mqtt', 'evidence'));
const wifiCsv = require('./wifi-csv')(root);
const boards = {
    INDOOR_S3: 'ESP32-S3 trong nhà',
    INDOOR_ESP32: 'ESP32 trong nhà',
    OUTDOOR_ESP32: 'ESP32 ngoài trời',
};
const idPattern = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
const identifier = /^[a-zA-Z0-9_.-]{1,80}$/;
const hour = 3_600_000;
const freshnessMs = 15_000;
const transport = {};

function writeReport(report) {
    const filename = path.join(runPath(report.id), 'summary.json');
    fs.writeFileSync(filename + '.tmp', JSON.stringify(report), { mode: 0o600 });
    fs.renameSync(filename + '.tmp', filename);
}

function runPath(id) {
    if (!idPattern.test(id ?? '')) throw new Error('Invalid run ID');
    return path.join(root, id);
}

function read(filename) {
    try { return fs.readFileSync(filename, 'utf8'); }
    catch (error) { if (error.code !== 'ENOENT') throw error; return ''; }
}

function list() {
    try {
        return fs.readdirSync(root, { withFileTypes: true })
            .filter(entry => entry.isDirectory() && idPattern.test(entry.name))
            .flatMap(({ name }) => {
                const content = read(path.join(runPath(name), 'summary.json'));
                if (!content) return [];
                const { id, startedAt, updatedAt, status, source, elapsedMs } = JSON.parse(content);
                return [{ id, startedAt, updatedAt, status, source, elapsedMs }];
            }).sort((a, b) => b.startedAt.localeCompare(a.startedAt));
    } catch (error) { if (error.code !== 'ENOENT') throw error; return []; }
}

function report(id) {
    const raw = read(path.join(runPath(id), 'summary.json'));
    if (!raw) return null;
    const result = JSON.parse(raw);
    if (result.status === 'running' && Date.now() - Date.parse(result.updatedAt) > 2 * result.intervalMs + 10_000) {
        result.status = 'stale';
    }
    return result;
}

function latest() {
    const runs = list();
    const selected = runs.find(run => run.status === 'completed' && run.source === 'hardware') || runs[0];
    return selected ? report(selected.id) : null;
}

function append(file, event) {
    fs.mkdirSync(path.dirname(file), { recursive: true, mode: 0o700 });
    fs.appendFileSync(file, JSON.stringify(event) + '\n', { mode: 0o600 });
}

function observe(input) {
    const event = {};
    for (const key of ['device_id', 'source', 'request_id', 'event', 'result', 'layer']) {
        if (typeof input[key] === 'string' && identifier.test(input[key])) event[key] = input[key];
    }
    if (!event.event) return;
    if (event.event === 'transport' && event.layer) transport[event.layer] = event.result;
    if (Number.isInteger(input.elapsed_ms)) event.elapsed_ms = input.elapsed_ms;
    if (typeof input.state === 'boolean') event.state = input.state;
    const filename = path.join(root, 'commands.jsonl');
    if (fs.statSync(filename, { throwIfNoEntry: false })?.size >= 2 * 1024 * 1024) {
        fs.renameSync(filename, filename + '.1');
    }
    append(filename, { timestamp: new Date().toISOString(), ...event });
    wifiCsv.observe(event);
}

function trace({ request, device } = {}) {
    if ((request && !identifier.test(request)) || (device && !identifier.test(device))) return [];
    return ['commands.jsonl.1', 'commands.jsonl'].flatMap(file =>
        read(path.join(root, file)).trim().split('\n').filter(Boolean).map(line => JSON.parse(line)))
        .filter(item => (!request || item.request_id === request) && (!device || item.device_id === device))
        .slice(-100).reverse();
}

function hours(report) {
    return (report.elapsedMs / hour).toFixed(2);
}

function criterion(report) {
    return report.status === 'completed' && report.elapsedMs > 24 * hour &&
        report.source === 'hardware' && report.mqttObservedMs > 24 * hour &&
        report.mqttDisconnects === 0 && report.rawComplete &&
        report.httpChecks > 0 && report.httpFailures === 0 && report.httpMissed === 0 &&
        Object.values(report.boards).every(board => board.received > 0 && board.offline === 0 && board.stale === 0 &&
            board.firstSeenMs <= report.elapsedMs - report.mqttObservedMs + freshnessMs &&
            report.elapsedMs - board.lastSeenMs <= freshnessMs)
        ? 'Đạt hơn 24 giờ theo tiêu chí quan sát MQTT và HTTP' : 'Chưa đạt tiêu chí hơn 24 giờ';
}

function sourceLabel(report) {
    return { hardware: 'Thiết bị thật (khai báo khi chạy)', fixture: 'Mô phỏng', unknown: 'Chưa xác nhận nguồn' }[report.source];
}

function normalizeDiagnostics(input, observedAt = new Date().toISOString()) {
    const count = value => Number.isSafeInteger(value) && value >= 0;
    const percent = value => value === null || (typeof value === 'number' && Number.isFinite(value) && value >= 0 && value <= 100);
    if (!input || input.schema_version !== 1 || input.board_id !== 'INDOOR_S3' ||
        !count(input.uptime_s) || !Array.isArray(input.boards) || input.boards.length !== 2 ||
        !input.links || !input.espnow_commands) return null;
    const children = {};
    for (const item of input.boards) {
        if (!['INDOOR_ESP32', 'OUTDOOR_ESP32'].includes(item?.board_id) ||
            children[item.board_id] || typeof item.online !== 'boolean' ||
            !count(item.age_s) || !count(item.connected_sec) || !count(item.disconnect_count) ||
            !count(item.rx_packets) || !count(item.lost_packets) || !count(item.restart_count) || !percent(item.loss_pct)) return null;
        children[item.board_id] = {
            online: item.online, age_s: item.age_s, connected_sec: item.connected_sec,
            disconnect_count: item.disconnect_count, rx_packets: item.rx_packets,
            lost_packets: item.lost_packets, restart_count: item.restart_count, loss_pct: item.loss_pct,
        };
    }
    if (!children.INDOOR_ESP32 || !children.OUTDOOR_ESP32) return null;
    const links = {};
    for (const name of ['wifi', 'mqtt']) {
        const item = input.links[name];
        if (!item || typeof item.online !== 'boolean' || !count(item.connected_sec) || !count(item.disconnect_count)) return null;
        links[name] = { online: item.online, connected_sec: item.connected_sec, disconnect_count: item.disconnect_count };
    }
    const commands = input.espnow_commands;
    if (![commands.requested, commands.acknowledged, commands.timeout, commands.failed].every(count) ||
        commands.acknowledged + commands.timeout + commands.failed > commands.requested ||
        !percent(commands.ack_pct) || !percent(commands.timeout_pct)) return null;
    return {
        schema_version: 1, board_id: 'INDOOR_S3', uptime_s: input.uptime_s, observedAt,
        boards: children, links,
        espnow_commands: {
            requested: commands.requested, acknowledged: commands.acknowledged,
            timeout: commands.timeout, failed: commands.failed,
            ack_pct: commands.ack_pct, timeout_pct: commands.timeout_pct,
        },
    };
}

function runStatus(status) {
    return { running: 'Đang chạy', completed: 'Đã hoàn thành', stopped: 'Đã dừng', stale: 'Mất cập nhật' }[status];
}

function cloud(report) {
    if (report?.source !== 'hardware') return null;
    return {
        id: report.id, status: report.status, updatedAt: report.updatedAt,
        overview: hours(report) + ' giờ · ' + runStatus(report.status),
        criterion: criterion(report),
        connectionEvents: report.timeline.filter(item => item.board).slice(-3).map(item =>
            boards[item.board] + ' · ' + item.label + ' · ' + item.at).join('\n') || 'Chưa ghi nhận biến động',
        boards: Object.fromEntries(Object.entries(report.boards).map(([id, board]) => [
            id, board.received ? board.received + ' gói · ' + board.offline + ' offline · ' +
                board.stale + ' quá hạn · ' + board.reconnects + ' nối lại · ' +
                (board.gaps ?? 'chưa đo') + ' gói thiếu' : 'Chưa nhận bản tin',
        ])),
    };
}

function csv(report) {
    const row = (...fields) => fields.map(value => '"' + String(value ?? '').replaceAll('"', '""') + '"').join(',');
    const extra = (diagBoard = '', board = {}, diagnostics = {}) => [diagBoard, board.connected_sec,
        board.disconnect_count, board.rx_packets, board.lost_packets, board.loss_pct,
        diagnostics.wifi?.connected_sec, diagnostics.wifi?.disconnect_count,
        diagnostics.mqtt?.connected_sec, diagnostics.mqtt?.disconnect_count,
        diagnostics.commands?.requested, diagnostics.commands?.acknowledged,
        diagnostics.commands?.timeout, diagnostics.commands?.failed,
        diagnostics.commands?.ack_pct, diagnostics.commands?.timeout_pct];
    const diag = report.s3Diagnostics;
    const commandStats = diag?.espnow_commands;
    return [
        row('run_id', 'source', 'status', 'started_at', 'updated_at', 'elapsed_ms', 'mqtt_observed_ms', 'board', 'received', 'gaps', 'offline', 'stale', 'reconnects', 'offline_ms', 'first_seen', 'last_seen', 'diag_board', 'connected_sec', 'disconnect_count', 'rx_packets', 'lost_packets', 'loss_pct', 'wifi_connected_sec', 'wifi_disconnects', 'mqtt_connected_sec', 'mqtt_disconnects', 'commands_requested', 'commands_acknowledged', 'commands_timeout', 'commands_failed', 'commands_ack_pct', 'commands_timeout_pct'),
        ...Object.entries(report.boards).map(([id, board]) => row(report.id, report.source, report.status,
            report.startedAt, report.updatedAt, report.elapsedMs, report.mqttObservedMs, id, board.received,
            board.gaps, board.offline, board.stale, board.reconnects, board.offlineMs, board.firstSeen, board.lastSeen, ...extra())),
        ...['INDOOR_ESP32', 'OUTDOOR_ESP32'].map(id => row(report.id, report.source, report.status,
            report.startedAt, report.updatedAt, report.elapsedMs, report.mqttObservedMs, '', '', '', '', '', '', '', '', '',
            ...extra(id, diag?.boards?.[id]))),
        row(report.id, report.source, report.status, report.startedAt, report.updatedAt,
            report.elapsedMs, report.mqttObservedMs, '', '', '', '', '', '', '', '', '',
            ...extra('INDOOR_S3', {}, { wifi: diag?.links?.wifi, mqtt: diag?.links?.mqtt, commands: commandStats })),
    ].join('\r\n') + '\r\n';
}

function html(report) {
    const escape = value => String(value ?? 'Chưa đo').replace(/[&<>"']/g, char =>
        ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[char]);
    const time = value => value ? new Intl.DateTimeFormat('vi-VN', {
        dateStyle: 'short', timeStyle: 'medium', timeZone: 'Asia/Ho_Chi_Minh',
    }).format(new Date(value)) : 'Chưa đo';
    const data = Object.entries(report.boards);
    const top = Math.max(1, ...data.map(([, board]) => board.received));
    const rows = data.map(([id, board]) => '<tr>' + [
        boards[id], board.received, board.gaps, board.offline, board.stale, board.reconnects,
        (board.offlineMs / 1000).toFixed(1), time(board.lastSeen),
    ].map(value => '<td>' + escape(value) + '</td>').join('') + '</tr>').join('');
    const bars = data.map(([id, board]) => '<p>' + escape(boards[id]) + ' · ' +
        board.received + ' bản tin<br><meter min="0" max="' + top + '" value="' + board.received + '"></meter></p>').join('');
    const events = report.timeline.map(item => '<li>' + escape(time(item.at)) + ' · ' +
        escape(boards[item.board] ?? 'Gateway') + ' · ' + escape(item.label) + '</li>').join('');
    const diagnostics = report.s3Diagnostics;
    const duration = seconds => Math.floor((seconds || 0) / 60) + 'p ' + ((seconds || 0) % 60) + 's';
    const lossRows = diagnostics ? ['INDOOR_ESP32', 'OUTDOOR_ESP32'].map(id => {
        const board = diagnostics.boards[id];
        return '<tr>' + [boards[id], board.online ? duration(board.connected_sec) : 'Mất kết nối',
            board.disconnect_count, board.rx_packets, board.lost_packets,
            board.loss_pct === null ? 'Chưa đo' : board.loss_pct + '%'].map(value => '<td>' + escape(value) + '</td>').join('') + '</tr>';
    }).join('') : '';
    const commandStats = diagnostics?.espnow_commands;
    const ackRate = commandStats?.ack_pct == null ? 'Chưa đo' : commandStats.ack_pct.toFixed(1) + '%';
    return '<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">' +
        '<title>Kết quả kiểm thử SmartHome</title><style>body{font:16px/1.5 system-ui,sans-serif;color:#17314d;margin:0 auto;max-width:62rem;padding:1.2rem}' +
        'small{color:#475569}.table{overflow:auto}table{border-collapse:collapse;width:100%;text-align:left}td,th{padding:.55rem;border-bottom:1px solid #dbe5ee}' +
        'meter{width:100%;height:1.1rem}h1,h2{line-height:1.2}li{margin:.4rem 0}code{overflow-wrap:anywhere}</style>' +
        '<main><h1>Kết quả kiểm thử SmartHome</h1><p>' + escape(sourceLabel(report)) + ' · ' + escape(runStatus(report.status)) +
        ' · <strong>' + hours(report) + ' giờ</strong></p><p><code>' + escape(report.id) + '</code><br>' +
        escape(time(report.startedAt)) + ' đến ' + escape(time(report.updatedAt)) + ' (giờ Việt Nam)</p><p>' +
        escape(criterion(report)) + '</p><p>Quan sát MQTT ' + (report.mqttObservedMs / hour).toFixed(2) +
        ' giờ. HTTP đạt ' + (report.httpChecks - report.httpFailures) + '/' + report.httpChecks + ' lượt.</p>' +
        '<h2>Bản tin đã nhận</h2>' + bars + '<div class="table"><table><thead><tr><th>Board</th><th>Nhận</th><th>Gói thiếu</th><th>Offline</th><th>Quá hạn</th><th>Nối lại</th><th>Gián đoạn (s)</th><th>Mẫu cuối</th></tr></thead><tbody>' +
        rows + '</tbody></table></div><h2>Chẩn đoán liên kết S3</h2>' +
        (diagnostics ? '<p>S3 Wi-Fi: ' + (diagnostics.links.wifi.online ? duration(diagnostics.links.wifi.connected_sec) : 'Mất kết nối') +
            ' · Rớt ' + diagnostics.links.wifi.disconnect_count + ' lần. MQTT: ' +
            (diagnostics.links.mqtt.online ? duration(diagnostics.links.mqtt.connected_sec) : 'Mất kết nối') +
            ' · Rớt ' + diagnostics.links.mqtt.disconnect_count + ' lần.</p>' +
            '<div class="table"><table><thead><tr><th>Board con</th><th>Kết nối</th><th>Rớt</th><th>Nhận</th><th>Mất</th><th>Tỉ lệ rớt</th></tr></thead><tbody>' +
            lossRows + '</tbody></table></div>' : '<p>Chưa nhận thống kê từ S3.</p>') +
        '<p>Lệnh ESP-NOW của S3 từ khi khởi động (mẫu cuối): yêu cầu ' + (commandStats?.requested ?? 'Chưa đo') + ' · ACK ' +
        (commandStats?.acknowledged ?? 'Chưa đo') + ' · Timeout ' + (commandStats?.timeout ?? 'Chưa đo') +
        ' · Lỗi khác ' + (commandStats?.failed ?? 'Chưa đo') + ' · Tỉ lệ ACK ' + ackRate + '</p><h2>Sự kiện gần nhất</h2>' +
        (events ? '<ol>' + events + '</ol>' : '<p>Chưa ghi nhận sự kiện kết nối.</p>') + '</main></html>';
}

function response(query) {
    const { id, format, request, device } = query;
    const json = 'application/json; charset=utf-8';
    if (format === 'health') return [200, json, { transport: { ...transport } }];
    if (format === 'trace') return [200, json, trace({ request, device })];
    if (!id) return [200, json, { runs: list(), latest: latest()?.id }];
    if (!idPattern.test(id)) return [400, json, { error: 'Mã đợt không hợp lệ' }];
    const result = report(id);
    if (!result) return [404, json, { error: 'Chưa có báo cáo' }];
    if (format === 'html') return [200, 'text/html; charset=utf-8', html(result), id + '.html'];
    if (format === 'csv') return [200, 'text/csv; charset=utf-8', '\ufeff' + csv(result), id + '.csv'];
    if (format === 'jsonl') return [200, 'application/x-ndjson', read(path.join(runPath(id), 'events.jsonl')), id + '.jsonl'];
    return [200, json, { ...result, criterion: criterion(result), sourceLabel: sourceLabel(result) }];
}

async function checkOtaDemo() {
    const response = await fetch('https://raw.githubusercontent.com/zronin-189/IoT_Smart_Home/OTA/version.json',
        { cache: 'no-store', signal: AbortSignal.timeout(8000) });
    if (!response.ok) throw new Error('Không đọc được thông tin OTA');
    return response.json();
}

module.exports = { checkOtaDemo, wifiCsv, root, boards, freshnessMs, append, runPath, writeReport, latest, observe, normalizeDiagnostics, cloud, response, criterion };
