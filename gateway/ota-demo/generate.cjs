const fs = require('node:fs');
const { join } = require('node:path');

const [kind, input, output] = process.argv.slice(2);
if (!['node-red', 'thingsboard'].includes(kind) || !input || !output || input === output) {
    throw new Error('Usage: node generate.cjs <node-red|thingsboard> <input.json> <new-output.json>');
}

const data = JSON.parse(fs.readFileSync(input, 'utf8'));
const prefix = 's3-ota-demo';
if (kind === 'node-red') {
    const router = data.find(node => node.id === 'thingsboard-publish');
    const home = data.find(node => node.id === 'telemetry-page');
    const legacyOtaPage = data.find(node => node.type === 'ui-page' && node.ui === home?.ui && node.path === '/ota');
    const sampleGroup = data.find(node => node.type === 'ui-group' && node.page === home?.id);
    const sampleTemplate = data.find(node => node.type === 'ui-template');
    const sampleTick = data.find(node => node.id === 'schedule-tick');
    if (!home || !sampleGroup || !sampleTemplate || !sampleTick || router?.outputs !== 8 ||
        !Array.isArray(router.wires) || router.wires.length !== 8 || router.func.includes('ota-demo/check') ||
        data.some(node => node.id?.startsWith(prefix) ||
            (node.type === 'ui-page' && node.ui === home.ui && node.path === '/ota' && node.id !== 'ota-page'))) {
        throw new Error('Existing flow structure differs or OTA already exists.');
    }
    if (legacyOtaPage?.id === 'ota-page') {
        legacyOtaPage.name = 'OTA cũ';
        legacyOtaPage.path = '/ota-legacy';
        legacyOtaPage.visible = false;
    }
    const page = prefix + '-page';
    const group = prefix + '-group';
    const panel = prefix + '-panel';
    const navGroup = 'ota-demo-nav-group';
    const z = router.z;
    router.func = fs.readFileSync(join(__dirname, 'controller.js'), 'utf8') + '\n' + router.func;
    router.outputs = 9;
    router.wires.push([panel]);
    const order = Math.max(...data.filter(node => node.type === 'ui-page' && node.ui === home.ui)
        .map(node => Number(node.order) || 0)) + 1;
    data.push(
        { ...home, id: page, name: 'OTA', path: '/ota', icon: 'system_update', order, visible: true },
        { ...sampleGroup, id: group, page, name: 'Ba board', showTitle: false, order: 1, visible: true, disabled: false },
        { ...sampleTemplate, id: panel, z, group, name: 'OTA S3 · Mô phỏng', order: 1, width: '12', height: '0',
            className: '', head: '', format: fs.readFileSync(join(__dirname, 'panel.html'), 'utf8'),
            x: 710, y: 620, wires: [[router.id]] },
        { ...sampleGroup, id: navGroup, page: home.id, name: 'Điều hướng', width: '12', height: '1',
            order: 0, showTitle: false, visible: true, disabled: false },
        { ...sampleTemplate, id: 'ota-demo-device-nav', z, group: navGroup,
            name: 'Mở demo OTA', order: 0, width: '12', height: '1', className: '', head: '',
            format: '<template><div class="device-ota-nav"><a href="/dashboard/ota">Mở demo OTA cho 3 board →</a></div></template><style>.device-ota-nav{padding:8px 0}.device-ota-nav a{display:inline-flex;align-items:center;gap:8px;border-radius:9px;background:#0f766e;color:white;font-weight:600;padding:10px 16px;text-decoration:none}.device-ota-nav a:hover{background:#115e59}</style>',
            x: 710, y: 700, wires: [] },
        { ...sampleTick, id: prefix + '-tick', z, name: 'OTA demo status', repeat: '5',
            topic: 'ota-demo/tick', x: 170, y: 620, wires: [[router.id]] }
    );
} else {
    const { widgets, states } = data.configuration;
    const state = Object.values(states).find(item => item.root);
    const layout = state.layouts.main.widgets;
    const sample = Object.values(widgets).find(widget =>
        widget.config.datasources?.[0]?.dataKeys?.some(key => key.name === 'indoor_s3_j3_status')) ||
        Object.values(widgets).find(widget =>
            widget.config.datasources?.[0]?.dataKeys?.some(key => key.name === 'ota_demo_current_version'));
    if (!sample) throw new Error('S3 datasource is missing.');
    const cards = [
        ['e159648c-6516-4ed7-9863-c68b937ade8e', '74a4a9ba-dbb2-4919-b734-7ca810349af3', 'S3_indoor', '5f909ba0-f17b-11f1-9c60-69ef0c4fdb88', 'S3'],
        ['8cf9a442-83f5-4b1c-8ea3-f3d3b72d0c31', 'eb59547c-cedc-4845-9525-1252f4357d81', 'base_indoor', 'dc35d4e0-f545-11f1-be7a-516f40ad85bc', 'ESP32'],
        ['a2bce2d1-9274-4e33-9b74-25a17a8de421', '5a43a5cf-06a5-422d-8f22-f24f9d01dd4c', 'base_outdoor', 'fb2074c0-f197-11f1-9c60-69ef0c4fdb88', 'ESP32 ngoài trời']
    ];
    const otaIds = new Set(cards.flatMap(([currentId, cloudId]) => [currentId, cloudId]));
    const occupied = Object.entries(layout).filter(([id]) => !otaIds.has(id)).map(([, item]) => item);
    const baseRow = Object.keys(widgets).length > 6
        ? Math.max(0, ...occupied.map(item => (item.row || 0) + (item.sizeY || 0))) : 0;
    const baseMobileOrder = Math.max(0, ...occupied.map(item => item.mobileOrder || 0)) + 1;
    cards.forEach(([currentId, cloudId, device, deviceId, label], index) => {
        for (const [id, key, suffix] of [[currentId, 'ota_demo_current_version', 'Phiên bản hiện tại'],
                                        [cloudId, 'ota_demo_cloud_version', 'Phiên bản GitHub']]) {
            const widget = structuredClone(sample);
            const source = widget.config.datasources[0];
            source.deviceId = deviceId;
            source.name = label;
            source.dataKeys = [{ name: key, type: 'timeseries', label: `${label} · ${suffix} (mô phỏng)`, color: '#0F766E', settings: {} }];
            const title = `${label} · ${suffix} (mô phỏng)`;
            Object.assign(widget.config, { title, actions: {}, decimals: null, units: '' });
            widget.config.settings.showDate = false;
            widget.config.settings.valueFont.size = 30;
            const row = baseRow + index * 4;
            const col = suffix === 'Phiên bản hiện tại' ? 0 : 12;
            Object.assign(widget, { id, sizeX: 12, sizeY: 4, row, col });
            widgets[id] = widget;
            layout[id] = { row, col, sizeX: 12, sizeY: 4,
                mobileOrder: baseMobileOrder + index * 2 + (suffix === 'Phiên bản hiện tại' ? 0 : 1), mobileHeight: 4 };
        }
    });
    const titleBase = data.title.replace(/(?: · OTA cho ba board| · OTA)+$/, '');
    data.title = titleBase.startsWith('OTA ·') ? 'OTA · Ba board' : `${titleBase} · OTA cho ba board`;
    data.name = data.title;
    state.name = data.title;
    if (!data.configuration.description?.includes('Ba cặp phiên bản OTA mô phỏng')) {
        data.configuration.description = `${data.configuration.description || ''} Ba cặp phiên bản OTA mô phỏng, chỉ đọc.`.trim();
    }
}
fs.writeFileSync(output, JSON.stringify(data, null, 2) + '\n', { flag: 'wx', mode: 0o600 });
