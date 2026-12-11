const fs = require('node:fs');
const path = require('node:path');
const { createHash, randomInt } = require('node:crypto');

const ASSETS = 'https://github.com/zronin-189/IoT_Smart_Home/releases/download/sw02-ota-result-20261209/';
const FRAME_TOPIC = 'home/SW02/ota/frame';
const ACK_TOPIC = 'home/SW02/ota/ack';
const CAPACITY = 224;
const MAGIC = 0x3241544f;
const BEGIN = 1, DATA = 2, FINISH = 3, ACK = 5, BOOT_QUERY = 6, BOOT_REPORT = 7;
const VALID = 2, INVALID = 3, ABORTED = 4;
const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
const SLOT_SIZE = 0x140000;
let busy = false;

async function readAsset(url, limit) {
    const response = await fetch(url, { signal: AbortSignal.timeout(30000) });
    if (!response.ok) throw Error('asset_download');
    const parts = [];
    let size = 0;
    for await (const part of response.body) {
        size += part.length;
        if (size > limit) throw Error('asset_too_large');
        parts.push(part);
    }
    return Buffer.concat(parts, size);
}

async function loadImage() {
    const manifest = JSON.parse(await readAsset(ASSETS + 'version.json', 4096));
    if (manifest.schema_version !== 1 || manifest.device_id !== 'SW02' ||
        manifest.hardware_id !== 'esp32-devkit-v1' || manifest.device_type !== 'smart_switch' ||
        !/^[a-zA-Z0-9_-]{1,32}$/.test(manifest.version) ||
        manifest.firmware_url !== ASSETS + 'file.bin' ||
        !Number.isInteger(manifest.size_bytes) || manifest.size_bytes < 24 || manifest.size_bytes > SLOT_SIZE ||
        !/^[a-f0-9]{64}$/.test(manifest.sha256)) throw Error('manifest_invalid');
    const image = await readAsset(manifest.firmware_url, manifest.size_bytes);
    const digest = createHash('sha256').update(image).digest();
    if (image.length !== manifest.size_bytes || image[0] !== 0xe9 || image.readUInt16LE(12) !== 0 ||
        digest.toString('hex') !== manifest.sha256) throw Error('image_invalid');
    return { manifest, image, digest };
}

function frameFor(session, kind, offset, payload) {
    const frame = Buffer.alloc(14 + CAPACITY);
    frame.writeUInt32LE(MAGIC, 0);
    frame.writeUInt32LE(session, 4);
    frame.writeUInt32LE(offset, 8);
    frame[12] = kind;
    frame[13] = payload.length;
    payload.copy(frame, 14);
    return frame;
}

function subscribe(client) {
    return new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(Error('broker_timeout')), 7000);
        client.once('connect', () => client.subscribe(ACK_TOPIC, { qos: 1 }, (error, granted) => {
            clearTimeout(timer);
            if (error || granted?.[0]?.qos > 1 || !granted?.length) reject(Error('broker_subscribe'));
            else resolve();
        }));
    });
}

async function exchange(client, session, kind, offset, payload = Buffer.alloc(0), attempts = 5) {
    const frame = frameFor(session, kind, offset, payload);
    for (let attempt = 0; attempt < attempts; attempt++) {
        const status = await new Promise(resolve => {
            const timer = setTimeout(() => finish(null), 1300);
            const finish = result => {
                clearTimeout(timer);
                client.off('message', receive);
                resolve(result);
            };
            const receive = (topic, ack, packet) => {
                if (topic !== ACK_TOPIC || packet.retain || ack.length !== frame.length ||
                    ack.readUInt32LE(0) !== MAGIC || ack.readUInt32LE(4) !== session ||
                    ack.readUInt32LE(8) !== offset) return;
                if (kind === BOOT_QUERY) {
                    if (ack[12] !== BOOT_REPORT || ack[13] !== 40) return;
                    const version = ack.subarray(21, 54).toString().split('\0')[0];
                    if (ack[18] > 1 || !/^[a-zA-Z0-9_-]{1,32}$/.test(version)) return;
                    return finish({ id: ack.readUInt32LE(14), slot: ack[18], state: ack[19], otherState: ack[20], version });
                }
                if (ack[12] === ACK && ack[13] === 2 && ack[14] === kind) finish(ack[15]);
            };
            client.on('message', receive);
            client.publish(FRAME_TOPIC, frame, { qos: 0, retain: false }, error => {
                if (error) finish(null);
            });
        });
        if (kind === BOOT_QUERY && status !== null) return status;
        if (status === 0) return;
        if (status !== null) throw Error('sw02_rejected_' + status);
    }
    throw Error('sw02_ack_timeout');
}

function bootOutcome(before, after, version) {
    if (before.id === after.id || after.state !== VALID) return null;
    if (after.slot !== before.slot && after.version === version) return 'success';
    if (after.slot === before.slot && after.version === before.version &&
        [INVALID, ABORTED].includes(after.otherState)) return 'rolled_back';
    return null;
}

async function readBoot(client, session) {
    return exchange(client, session, BOOT_QUERY, randomInt(1, 0x100000000), Buffer.alloc(0), 1);
}

const labels = {
    downloading: 'Đang tải firmware',
    transferring: 'Đang gửi firmware',
    reboot_pending: 'Chờ khởi động lại',
    success: 'Cập nhật thành công',
    rolled_back: 'Đã quay về bản cũ',
    unconfirmed: 'Chưa xác nhận sau reboot',
    interrupted: 'Đã dừng truyền',
    failed: 'Cập nhật thất bại',
};

async function configuredImage() {
    if (process.env.SW02_OTA_ROLLBACK_TEST !== '1') return loadImage();
    const image = fs.readFileSync(path.join(__dirname, '..', '.agent', 'sw02_result_probe-build', 'sw02_result_probe.ino.bin'));
    if (image.length < 24 || image.length > SLOT_SIZE || image[0] !== 0xe9 || image.readUInt16LE(12) !== 0)
        throw Error('image_invalid');
    return { manifest: { version: 'sw02_result_probe' }, image, digest: createHash('sha256').update(image).digest() };
}

function start(publish, { interrupt = false, imageSource = configuredImage } = {}) {
    const broker = process.env.SW02_OTA_MQTT_URL;
    if (!broker) return { success: false, error: 'ota_disabled' };
    if (busy) return { success: false, error: 'ota_busy' };
    busy = true;
    let client;
    let version = '';
    let running = null;
    const report = (status, percent = 0, error = '') => {
        const location = running ? ` · ${running.version} · app${running.slot}` : '';
        publish({
            ota_sw02_status: status, ota_sw02_percent: percent, ota_sw02_version: version, ota_sw02_error: error,
            ota_sw02_running_version: running?.version ?? '', ota_sw02_running_slot: running ? `app${running.slot}` : '',
            ota_sw02_summary: labels[status] + location,
        });
    };
    (async () => {
        report('downloading');
        const { manifest, image, digest } = await imageSource();
        version = manifest.version;
        const password = fs.readFileSync(path.join(__dirname, 'mqtt', 'gateway.password'), 'utf8').trim();
        client = require('mqtt').connect(broker, { username: 'gateway', password, reconnectPeriod: 0 });
        client.on('error', () => {});
        await subscribe(client);
        const session = randomInt(1, 0x100000000);
        for (let attempt = 0; attempt < 5 && !running; ++attempt) {
            try { running = await readBoot(client, session); } catch (error) {
                if (error.message !== 'sw02_ack_timeout') throw error;
            }
        }
        if (!running) throw Error('sw02_boot_query_timeout');
        const before = running;
        const deadline = Date.now() + 420000;
        await exchange(client, session, BEGIN, image.length, digest);
        report('transferring');
        for (let offset = 0; offset < image.length; offset += CAPACITY) {
            if (Date.now() >= deadline) throw Error('sw02_transfer_timeout');
            await exchange(client, session, DATA, offset, image.subarray(offset, offset + CAPACITY));
            if (interrupt && offset >= 4096) {
                report('interrupted');
                return;
            }
            if (offset % (CAPACITY * 128) === 0) report('transferring', Math.floor(100 * offset / image.length));
        }
        await exchange(client, session, FINISH, image.length);
        report('reboot_pending', 100);
        for (let attempt = 0; attempt < 22; ++attempt) {
            await wait(2000);
            let after;
            try { after = await readBoot(client, session); } catch (error) {
                if (error.message !== 'sw02_ack_timeout') throw error;
                continue;
            }
            const result = bootOutcome(before, after, version);
            if (after.id !== before.id) running = after;
            if (result) { report(result, 100); return; }
        }
        running = null;
        report('unconfirmed', 100, 'sw02_boot_unconfirmed');
    })().catch(error => {
        const code = /^sw02_|^broker_|^asset_|^image_|^manifest_/.test(error.message) ? error.message : 'ota_failed';
        report('failed', 0, code);
    }).finally(() => {
        client?.end(true);
        busy = false;
    });
    return { success: true, status: 'accepted' };
}

module.exports = { start, bootOutcome };
