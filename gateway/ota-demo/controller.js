if (typeof msg.topic === 'string' && msg.topic.startsWith('ota-demo/')) {
    const adapter = context.get('adapter');
    const ready = () => adapter?.isReady?.() === true;
    const defaults = [
        { id: 'INDOOR_S3', device: 'S3_indoor', name: 'ESP32-S3 trong nhà', transport: 'Wi-Fi', current: 'v1.0.2' },
        { id: 'INDOOR_ESP32', device: 'base_indoor', name: 'ESP32 trong nhà', transport: 'Wi-Fi', current: 'v1.0.2' },
        { id: 'OUTDOOR_ESP32', device: 'base_outdoor', name: 'ESP32 ngoài trời', transport: 'ESP-NOW qua S3', current: 'v1.0.2' }
    ];
    const folders = { INDOOR_S3: 'S3_indoor', INDOOR_ESP32: 'Base_indoor', OUTDOOR_ESP32: 'Base_outdoor' };
    const saved = context.get('otaDemo');
    const state = saved?.boards?.length === defaults.length ? saved : {
        boards: defaults.map(board => ({
            ...board,
            current: board.id === 'INDOOR_S3' && /^v\d+\.\d+\.\d+$/.test(saved?.current || '')
                ? saved.current : board.current,
            cloud: '', file: '', busy: false, status: ''
        }))
    };
    state.manifestLoaded = state.manifestLoaded === true;
    state.manifestAttempted = state.manifestAttempted === true;
    state.manifestBusy = state.manifestBusy === true;
    const show = () => {
        context.set('otaDemo', state);
        node.send([null, null, null, null, null, null, null, null, {
            payload: {
                boards: state.boards,
                ready: ready(),
                status: ready() ? 'Bản mô phỏng; không tải hoặc ghi firmware.' : 'Chỉ khả dụng khi có Internet.'
            }
        }]);
    };
    const publish = board => {
        if (adapter?.otaDemoApiVersion === 1) return adapter.reportOtaDemo?.(board);
        if (board.id === 'INDOOR_S3') return adapter?.reportOtaDemo?.(board.current, board.cloud || 'Chưa kiểm tra');
    };
    const applyManifest = manifest => {
        if (!ready() || manifest?.simulation !== true ||
            typeof manifest.version !== 'string' || !/^v\d+\.\d+\.\d+$/.test(manifest.version)) {
            throw new Error('Invalid OTA demo manifest');
        }
        for (const board of state.boards) {
            const canonical = defaults.find(item => item.id === board.id);
            if (!canonical) throw new Error('Invalid OTA demo board');
            board.device = canonical.device;
            board.name = canonical.name;
            board.transport = canonical.transport;
            const target = manifest.targets?.find(item => item.board === board.id);
            if (target?.simulation !== true || target.device !== board.device ||
                target.file !== folders[board.id] + '/' + target.filename ||
                typeof target.file !== 'string' || !/^[a-z0-9-]+-v\d+\.\d+\.\d+(?:-demo)?\.bin$/.test(target.file.split('/').at(-1)) ||
                typeof target.sha256 !== 'string' || !/^[a-f0-9]{64}$/.test(target.sha256) ||
                ![`-${manifest.version}.bin`, `-${manifest.version}-demo.bin`].some(suffix => target.file.endsWith(suffix))) {
                throw new Error('Invalid OTA demo target');
            }
            board.cloud = manifest.version;
            board.file = target.file;
            board.status = board.cloud === board.current ? 'Hai phiên bản đã đồng bộ.' : 'Có bản demo mới để mô phỏng.';
        }
        state.manifestLoaded = true;
    };
    const loadManifest = () => {
        if (!ready() || state.manifestLoaded || state.manifestAttempted || state.manifestBusy) return;
        state.manifestAttempted = true;
        state.manifestBusy = true;
        state.boards.forEach(item => {
            item.busy = true;
            item.status = 'Đang đọc manifest demo trên GitHub…';
        });
        show();
        Promise.resolve().then(() => adapter.checkOtaDemo()).then(applyManifest).catch(() => {
            state.boards.forEach(item => { item.status = 'Không đọc được manifest demo trên GitHub. Hãy thử lại.'; });
        }).finally(() => {
            state.manifestBusy = false;
            state.boards.forEach(item => { item.busy = false; });
            state.boards.forEach(publish);
            show();
        });
    };
    const boardId = msg.payload?.board;
    const board = state.boards.find(item => item.id === boardId);

    if (msg.topic === 'ota-demo/tick') {
        if (ready()) {
            state.boards.forEach(publish);
            loadManifest();
        }
    } else if (msg.topic === 'ota-demo/check' && board && ready() && !board.busy) {
        board.busy = true;
        board.cloud = '';
        board.file = '';
        board.status = 'Đang đọc manifest trên GitHub…';
        show();
        state.manifestAttempted = true;
        Promise.resolve().then(() => adapter.checkOtaDemo()).then(applyManifest).catch(() => {
            state.boards.forEach(item => { item.status = 'Không đọc được manifest demo trên GitHub. Hãy thử lại.'; });
        }).finally(() => {
            board.busy = false;
            state.boards.forEach(publish);
            show();
        });
    } else if (msg.topic === 'ota-demo/update' && board && ready() && board.cloud &&
               board.cloud !== board.current && !board.busy) {
        board.busy = true;
        board.status = `Đang mô phỏng cập nhật qua ${board.transport}…`;
        show();
        setTimeout(() => {
            const online = ready();
            if (online) board.current = board.cloud;
            board.busy = false;
            board.status = online ? 'Hoàn tất mô phỏng; firmware thật không đổi.' :
                'Mất Internet trong lúc mô phỏng. Hãy thử lại.';
            if (online) publish(board);
            show();
        }, 1800);
    }
    show();
    return null;
}
