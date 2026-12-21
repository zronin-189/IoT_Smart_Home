'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');

const columns = 'session timestamp row type board port layer result reason request_id elapsed_ms online connected_s age_s disconnects received missing loss_pct overdue module temperature_c humidity_pct command opto sample_at boot'.split(' ');
const ids = ['INDOOR_S3', 'INDOOR_ESP32', 'OUTDOOR_ESP32'];
const cell = value => {
    let text = String(value ?? '');
    if (typeof value === 'string' && /^[\s]*[=+@-]/.test(text)) text = "'" + text;
    return '"' + text.replaceAll('"', '""') + '"';
};
const line = values => values.map(cell).join(',') + '\r\n';

const boardNames = ['S3 trong nhà', 'Base trong nhà', 'Base ngoài trời'];
const labels = {
    BAT_DAU: 'Bắt đầu', KET_THUC: 'Kết thúc', GIAN_DOAN: 'Gián đoạn ghi',
    ONLINE: 'Đang kết nối', OFFLINE: 'Mất kết nối', CHUA_CO_MAU_MOI: 'Chưa có mẫu mới',
    PHIEN: 'Phiên đo', LENH: 'Lệnh', KET_NOI: 'Kết nối', DOI_CONG: 'Thay đổi cổng',
    SU_KIEN: 'Sự kiện gateway', request: 'Nhận yêu cầu', dispatch: 'Gửi lệnh',
    ack: 'Xác nhận lệnh', result: 'Kết quả lệnh', transport: 'Đường truyền',
    requested: 'Đã yêu cầu', dispatched: 'Đã gửi', sent: 'Đã gửi', received: 'Đã nhận',
    confirmed: 'Đã xác nhận', success: 'Thành công', timeout: 'Hết hạn',
    offline: 'Mất kết nối', online: 'Đang kết nối', unavailable: 'Không khả dụng',
    failed: 'Thất bại', rejected: 'Bị từ chối', ignored: 'Bỏ qua', queued: 'Đã xếp gửi',
    busy: 'Đang xử lý lệnh trước', invalid_command: 'Lệnh không hợp lệ',
    opto_mismatch: 'Opto chưa khớp', mismatch: 'Trạng thái chưa khớp', pending: 'Đang chờ',
    mqtt: 'MQTT', local: 'Nội bộ', thingsboard: 'ThingsBoard',
    empty: 'Trống', switch: 'Công tắc (chưa rõ loại)', light: 'Quang trở', invalid: 'Không nhận diện',
    light_switch: 'Công tắc đèn', fan_switch: 'Công tắc quạt',
    dht11: 'DHT11', true: 'Bật', false: 'Tắt',
};
const label = value => value ? (labels[value] ?? value) : '';
const boardLabel = id => boardNames[ids.indexOf(id)] ?? '';
const ports = ['J3', 'J4'];
const switchKinds = new Set(['switch', 'light_switch', 'fan_switch']);
const vietnamClock = new Intl.DateTimeFormat('sv-SE', {
    timeZone: 'Asia/Ho_Chi_Minh', dateStyle: 'short', timeStyle: 'medium',
});

function localTime(value) {
    const date = new Date(value);
    return Number.isNaN(date.getTime()) ? ['', ''] : vietnamClock.format(date).split(' ');
}

function portSummary(sample) {
    if (!sample?.module) return '';
    if (sample.module === 'dht11') {
        return [sample.temperature_c !== '' ? sample.temperature_c + ' °C' : '',
            sample.humidity_pct !== '' ? sample.humidity_pct + '%' : ''].filter(Boolean).join(' / ');
    }
    if (switchKinds.has(sample.module)) {
        const state = [sample.command ? 'Lệnh: ' + label(sample.command) : '',
            sample.opto ? 'Opto: ' + label(sample.opto) : '']
            .filter(Boolean).join(' · ');
        return [label(sample.module), state].filter(Boolean).join(' | ');
    }
    return label(sample.module);
}

function parseRows(raw) {
    return raw.split('\r\n').slice(1).flatMap(text => {
        const fields = [...text.matchAll(/"((?:[^"]|"")*)"(?=,|$)/g)];
        if (fields.length !== columns.length) return [];
        return [Object.fromEntries(columns.map((key, i) => [key, fields[i][1].replaceAll('""', '"')]))];
    });
}

function eventRows(rows) {
    const lastPort = new Map();
    return rows.flatMap(row => {
        const key = row.board + row.port;
        const previous = lastPort.get(key);
        if (row.type === 'MAU_CONG' || row.type === 'DOI_CONG') {
            const sameModule = previous?.module === row.module;
            const current = { ...row };
            // Older sessions alternated partial switch samples from MQTT state and telemetry.
            if (sameModule && switchKinds.has(row.module)) {
                current.command ||= previous.command;
                current.opto ||= previous.opto;
            }
            if (row.module || row.type === 'DOI_CONG') lastPort.set(key, current);
            if (row.type === 'MAU_CONG' ||
                (sameModule && current.command === previous.command && current.opto === previous.opto)) return [];
            return [current];
        }
        if (row.type === 'KET_NOI' && row.result === 'OFFLINE') {
            for (const port of ports) lastPort.delete(row.board + port);
        }
        if (row.type === 'MAU_BOARD' || (row.reason === 'transport' && row.layer === 'thingsboard')) return [];
        return [{ ...row, module: row.module || previous?.module }];
    });
}

function exportRows(rows, view) {
    if (view === 'events') {
        const header = ['Ngày', 'Giờ (UTC+7)', 'Bo mạch', 'Cổng', 'Loại sự kiện',
            'Chặng hoặc lý do', 'Kết quả', 'Độ trễ (ms)', 'Trạng thái công tắc', 'Opto', 'Loại công tắc'];
        return [header, ...eventRows(rows).map(r => [
            ...localTime(r.timestamp), boardLabel(r.board), r.port, label(r.type),
            [label(r.layer), label(r.reason)].filter(Boolean).join(' · '),
            label(r.result), r.elapsed_ms, label(r.command), label(r.opto),
            switchKinds.has(r.module) ? label(r.module) : '',
        ])];
    }
    const groups = ['Ngày', 'Giờ (UTC+7)', ...boardNames.flatMap(name => [name, '', ''])];
    const header = ['', '', ...boardNames.flatMap(() => ['Kết nối', ...ports])];
    const samples = new Map();
    for (const r of rows) {
        if (r.type !== 'MAU_BOARD' && r.type !== 'MAU_CONG') continue;
        if (!samples.has(r.timestamp)) samples.set(r.timestamp, new Map());
        samples.get(r.timestamp).set(r.board + r.port, r);
    }
    return [groups, header, ...[...samples].map(([time, values]) => [
        ...localTime(time), ...ids.flatMap(id => [
            label(values.get(id)?.result),
            ...ports.map(port => portSummary(values.get(id + port))),
        ]),
    ])];
}

async function exportWorkbook(rows) {
    const { Workbook } = require('exceljs');
    const workbook = new Workbook();
    for (const [view, name, headerRows, widthLimits] of [
        ['status', 'Trạng thái thiết bị', 2, [12, 14, 17, 23, 23, 17, 23, 23, 17, 23, 23]],
        ['events', 'Nhật ký sự kiện', 1, [12, 15, 19, 8, 18, 26, 23, 14, 17, 8, 23]],
    ]) {
        const sheet = workbook.addWorksheet(name, {
            views: [{ state: 'frozen', ySplit: headerRows, showGridLines: false, zoomScale: 90 }],
        });
        const table = exportRows(rows, view);
        const widths = [12, 14, ...widthLimits.slice(2).map(() => 6)];
        for (let i = view === 'status' ? 1 : 0; i < table.length; i++) {
            table[i].forEach((value, column) => {
                if (column < 2) return;
                const padding = i < headerRows && view === 'events' ? 5 : 2;
                const content = String(value ?? '').length + padding;
                widths[column] = Math.max(widths[column], Math.min(widthLimits[column], content));
            });
        }
        sheet.columns = widths.map(width => ({ width }));
        sheet.getColumn(1).numFmt = 'dd/mm/yyyy';
        sheet.getColumn(2).numFmt = 'hh:mm:ss';
        sheet.addRows(table.slice(0, headerRows));
        for (const [day, time, ...values] of table.slice(headerRows)) {
            const [hour, minute, second] = time.split(':').map(Number);
            if (view === 'events' && /^\d+$/.test(values[5])) values[5] = Number(values[5]);
            const row = sheet.addRow([day ? new Date(day + 'T00:00:00Z') : null,
                time ? (hour * 3600 + minute * 60 + second) / 86400 : null,
                ...values.map(value => value === '' ? null : value)]);
            let lines = 1;
            row.eachCell((bodyCell, column) => {
                if (column < 3) return;
                bodyCell.alignment = { vertical: 'middle', wrapText: true };
                const limit = widths[column - 1] - 1;
                let lineCount = 1;
                let used = 0;
                for (const word of String(bodyCell.value).split(/\s+/)) {
                    if (used && used + word.length + 1 > limit) {
                        lineCount++;
                        used = 0;
                    }
                    used += (used ? 1 : 0) + word.length;
                }
                lines = Math.max(lines, lineCount);
            });
            if (lines > 1) row.height = 15 * lines + 2;
        }
        if (view === 'status') {
            for (const range of ['A1:A2', 'B1:B2', 'C1:E1', 'F1:H1', 'I1:K1']) sheet.mergeCells(range);
        } else {
            sheet.autoFilter = 'A1:K' + sheet.rowCount;
        }
        for (let rowIndex = 1; rowIndex <= headerRows; rowIndex++) {
            const row = sheet.getRow(rowIndex);
            row.height = view === 'events' ? 31 : 21;
            row.eachCell({ includeEmpty: true }, headerCell => {
                headerCell.font = { bold: true, color: { argb: 'FFFFFFFF' } };
                headerCell.fill = { type: 'pattern', pattern: 'solid', fgColor: { argb: 'FF176C85' } };
                headerCell.alignment = { horizontal: 'center', vertical: 'middle', wrapText: true };
            });
        }
    }
    const buffer = await workbook.xlsx.writeBuffer();
    return Buffer.from(buffer).toString('base64');
}

module.exports = function wifiCsv(root) {
    const dir = path.join(root, 'wifi-csv');
    const marker = path.join(dir, 'latest.json');
    const boardData = new Map();
    const portData = new Map();
    const online = new Map();
    let run;
    let lastSample = 0;

    function write(data, now = Date.now()) {
        const row = run.row + 1;
        const values = { session: run.id, timestamp: new Date(now).toISOString(), row, ...data };
        fs.appendFileSync(run.file, line(columns.map(key => values[key])));
        run.row = row;
    }

    // A gateway restart ends continuous observation. Preserve the prior file for download.
    if (fs.existsSync(marker)) {
        const saved = JSON.parse(fs.readFileSync(marker, 'utf8'));
        if (/^[0-9a-f-]{36}$/.test(saved.id)) {
            run = { ...saved, file: path.join(dir, saved.id + '.csv') };
            const content = fs.readFileSync(run.file, 'utf8');
            run.row = content.split('\r\n').length - 2;
            if (!/\r\n"[^"]+","[^"]+","\d+","PHIEN","","","","(?:KET_THUC|GIAN_DOAN)"/.test(content)) {
                write({ type: 'PHIEN', result: 'GIAN_DOAN', reason: 'Gateway khởi động lại, khoảng mất quan sát chưa xác định' });
            }
            run.active = false;
        }
    }

    function boardRow(board, now) {
        const data = boardData.get(board) || {};
        const age = Number.isFinite(data.at) ? now - data.at : null;
        const fresh = age != null && age >= 0 && age <= 15000;
        const state = fresh ? data.online : undefined;
        return { type: 'MAU_BOARD', board, layer: data.layer,
            result: state == null ? 'CHUA_CO_MAU_MOI' : state ? 'ONLINE' : 'OFFLINE',
            online: state, age_s: age == null ? null : Math.floor(age / 1000),
            connected_s: fresh ? data.connected : null, disconnects: fresh ? data.disconnects : null,
            received: fresh ? data.received : null, missing: fresh ? data.missing : null,
            loss_pct: fresh ? data.loss : null, overdue: data.overdue, boot: data.boot };
    }

    function tick(now = Date.now(), force = false) {
        if (!run?.active) return;
        for (const board of ids) {
            const row = boardRow(board, now);
            const state = row.online ?? (boardData.has(board) ? false : undefined);
            if (state !== undefined && online.get(board) !== state) {
                if (online.has(board)) write({ ...row, type: 'KET_NOI', result: state ? 'ONLINE' : 'OFFLINE' }, now);
                online.set(board, state);
            }
            if (!force && now - lastSample < 30000) continue;
            write(row, now);
            for (const port of ['J3', 'J4']) {
                const p = portData.get(board + '_' + port);
                const fresh = row.online === true && p && now - p.at >= 0 && now - p.at < 25000;
                write({ type: 'MAU_CONG', board, port, result: fresh ? 'QUAN_SAT' : 'CHUA_CO_MAU_MOI',
                    module: fresh ? p.kind : null, temperature_c: fresh ? p.temperature : null,
                    humidity_pct: fresh ? p.humidity : null, command: fresh ? p.command : null,
                    opto: fresh ? p.opto : null, sample_at: fresh ? new Date(p.at).toISOString() : null }, now);
            }
        }
        if (force || now - lastSample >= 30000) lastSample = now;
    }

    return {
        tick,
        board(id, sample) { boardData.set(id, sample); },
        port(id, sample) {
            const previous = portData.get(id);
            portData.set(id, sample);
            if (!run?.active || !previous || (previous.opto === sample.opto && previous.command === sample.command && previous.kind === sample.kind)) return;
            const [,, port] = id.split('_');
            write({ type: 'DOI_CONG', board: id.slice(0, -3), port, module: sample.kind,
                opto: sample.opto, command: sample.command });
        },
        observe(event) {
            if (!run?.active) return;
            const match = /^(INDOOR_S3|INDOOR_ESP32|OUTDOOR_ESP32)(?:_(J[34]))?$/.exec(event.device_id ?? '');
            const sample = match?.[2] && portData.get(event.device_id);
            const age = sample ? Date.now() - sample.at : Infinity;
            write({ type: event.request_id ? 'LENH' : 'SU_KIEN', board: match?.[1], port: match?.[2],
                module: age >= 0 && age < 25000 ? sample.kind : undefined,
                layer: event.layer, result: event.result, reason: event.event,
                request_id: event.request_id, elapsed_ms: event.elapsed_ms, command: event.state });
        },
        action(action, { session, view } = {}) {
            if (action === 'start' && !run?.active) {
                fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
                const id = randomUUID();
                const file = path.join(dir, id + '.csv');
                const name = 'kiem-thu-wifi_' + new Date().toISOString().replace(/[:.]/g, '-') + '.csv';
                fs.writeFileSync(file, '\ufeff' + line(columns), { flag: 'wx', mode: 0o600 });
                fs.writeFileSync(marker + '.tmp', JSON.stringify({ id, name }), { mode: 0o600 });
                fs.renameSync(marker + '.tmp', marker);
                run = { id, file, name, active: true, row: 0 };
                online.clear();
                write({ type: 'PHIEN', result: 'BAT_DAU' });
                tick(Date.now(), true);
            }
            if (action === 'stop' && run?.active) {
                tick(Date.now(), true);
                write({ type: 'PHIEN', result: 'KET_THUC' });
                run.active = false;
            }
            const sessions = run ? fs.readdirSync(dir)
                .filter(file => /^[0-9a-f-]{36}\.csv$/.test(file))
                .map(file => ({ id: file.slice(0, -4), updated: fs.statSync(path.join(dir, file)).mtimeMs }))
                .sort((a, b) => b.updated - a.updated)
                .map(item => ({ id: item.id, time: new Date(item.updated).toISOString() })) : [];
            const selected = sessions.find(item => item.id === session) ?? sessions[0];
            const state = { active: run?.active ?? false, current: run?.id, sessions };
            if (action !== 'download' || !selected) return state;
            const raw = fs.readFileSync(path.join(dir, selected.id + '.csv'), 'utf8');
            const rows = parseRows(raw);
            if (view === 'excel') {
                return exportWorkbook(rows).then(xlsx => ({
                    ...state, name: 'bao-cao-wifi_' + selected.id + '.xlsx', xlsx,
                }));
            }
            const kind = view === 'events' ? 'su-kien' : 'trang-thai';
            return { ...state, name: kind + '_' + selected.id + '.csv', csv: '\ufeff' + exportRows(rows, view).map(line).join('') };
        }
    };
};
