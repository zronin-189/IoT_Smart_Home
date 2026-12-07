const DEVICE_ID = /^[A-Za-z0-9_-]{1,32}$/;
const REQUEST_ID = /^[A-Za-z0-9_-]{1,64}$/;
const MULTI_CHANNEL_SCHEMA = '1.1';

function isObject(value) {
    return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function failure(error) {
    return { ok: false, error };
}

function idsOf(info, key) {
    return info.capabilities[key].map(channel => channel.id);
}

function validateInfo(deviceId, value) {
    if (!DEVICE_ID.test(deviceId) || !isObject(value)) return failure('invalid_info');
    if (value.schema_version === 1) {
        if (typeof value.device_type !== 'string' || typeof value.hardware_id !== 'string' ||
            typeof value.firmware_version !== 'string' || typeof value.mock !== 'boolean') return failure('invalid_legacy_info');
        return { ok: true, revision: 1, legacy: true, deviceId, value };
    }
    if (value.schema_version !== MULTI_CHANNEL_SCHEMA || value.device_id !== deviceId ||
        !Number.isSafeInteger(value.capability_revision) || value.capability_revision < 1 ||
        typeof value.device_type !== 'string' || typeof value.firmware_version !== 'string' ||
        !['direct', 'indirect'].includes(value.connection_type) || !isObject(value.capabilities)) {
        return failure('invalid_multi_info');
    }
    if (value.connection_type === 'indirect' &&
        (typeof value.parent_id !== 'string' || !DEVICE_ID.test(value.parent_id) || value.parent_id === deviceId)) {
        return failure('invalid_parent');
    }
    if (value.connection_type === 'direct' && value.parent_id !== undefined) return failure('unexpected_parent');

    const capabilities = value.capabilities;
    for (const key of ['switches', 'sensors', 'energy']) {
        if (!Array.isArray(capabilities[key])) return failure('invalid_capabilities');
    }
    const channelIds = [];
    for (const channel of capabilities.switches) {
        if (!isObject(channel) || typeof channel.id !== 'string' || !DEVICE_ID.test(channel.id)) return failure('invalid_switch_channel');
        channelIds.push(channel.id);
    }
    for (const channel of capabilities.sensors) {
        if (!isObject(channel) || typeof channel.id !== 'string' || !DEVICE_ID.test(channel.id) ||
            typeof channel.type !== 'string' || typeof channel.unit !== 'string') return failure('invalid_sensor_channel');
        channelIds.push(channel.id);
    }
    for (const channel of capabilities.energy) {
        if (!isObject(channel) || typeof channel.id !== 'string' || !DEVICE_ID.test(channel.id) ||
            typeof channel.type !== 'string') return failure('invalid_energy_channel');
        channelIds.push(channel.id);
    }
    if (new Set(channelIds).size !== channelIds.length) return failure('duplicate_channel');
    if (value.channel_presence !== undefined) {
        if (!isObject(value.channel_presence)) return failure('invalid_channel_presence');
        const knownChannels = new Set(channelIds);
        for (const [id, presence] of Object.entries(value.channel_presence)) {
            if (!knownChannels.has(id) || !isObject(presence) ||
                typeof presence.present !== 'boolean' ||
                (presence.detected_kind !== null && typeof presence.detected_kind !== 'string')) {
                return failure('invalid_channel_presence');
            }
            if (!presence.present && presence.detected_kind !== null) return failure('invalid_channel_presence');
        }
    }
    return { ok: true, revision: 1.1, legacy: false, deviceId, value };
}

function validateTelemetry(value, info) {
    if (!isObject(value)) return failure('invalid_telemetry');
    if (value.schema_version === 1) {
        if (!Number.isSafeInteger(value.seq) || value.seq < 0 ||
            !Number.isFinite(value.temperature) || !Number.isFinite(value.humidity) ||
            !Number.isFinite(value.power) || !Number.isInteger(value.rssi) ||
            !Number.isSafeInteger(value.uptime_s) || value.uptime_s < 0 || typeof value.simulated !== 'boolean') {
            return failure('invalid_legacy_telemetry');
        }
        return { ok: true, revision: 1, legacy: true, value };
    }
    if (value.schema_version !== MULTI_CHANNEL_SCHEMA || typeof value.boot_id !== 'string' ||
        !value.boot_id || value.boot_id.length > 64 || !Number.isSafeInteger(value.seq) || value.seq < 0 ||
        typeof value.simulated !== 'boolean' || !isObject(value.sensors) || !info || info.legacy) {
        return failure('invalid_multi_telemetry');
    }
    const allowed = new Set(idsOf(info.value, 'sensors'));
    for (const [id, sample] of Object.entries(value.sensors)) {
        if (!allowed.has(id) || !isObject(sample) || !['valid', 'invalid'].includes(sample.quality)) return failure('unknown_or_invalid_sensor');
        if (sample.quality === 'valid' && !Number.isFinite(sample.value)) return failure('invalid_sensor_value');
        if (sample.quality === 'invalid' && sample.value !== null) return failure('invalid_sensor_quality');
    }
    return { ok: true, revision: 1.1, legacy: false, value };
}

function validateCommand(value, info) {
    if (!isObject(value) || typeof value.request_id !== 'string' || !REQUEST_ID.test(value.request_id) ||
        value.action !== 'set_switch' || typeof value.value !== 'boolean') return failure('invalid_command');
    if (value.schema_version === undefined || value.schema_version === 1) {
        if (value.channel_id !== undefined) return failure('legacy_channel_not_supported');
        return { ok: true, revision: 1, legacy: true, value };
    }
    if (value.schema_version !== MULTI_CHANNEL_SCHEMA || !info || info.legacy ||
        typeof value.channel_id !== 'string' || !idsOf(info.value, 'switches').includes(value.channel_id)) {
        return failure('unknown_or_missing_switch_channel');
    }
    return { ok: true, revision: 1.1, legacy: false, value };
}

function validateAck(value, info) {
    if (!isObject(value) || typeof value.request_id !== 'string' || !REQUEST_ID.test(value.request_id) ||
        typeof value.success !== 'boolean') return failure('invalid_ack');
    if (value.schema_version === undefined || value.schema_version === 1) {
        if (value.success && typeof value.switch_state !== 'boolean') return failure('invalid_legacy_ack');
        return { ok: true, revision: 1, legacy: true, value };
    }
    if (value.schema_version !== MULTI_CHANNEL_SCHEMA || !info || info.legacy ||
        typeof value.channel_id !== 'string' || !idsOf(info.value, 'switches').includes(value.channel_id) ||
        (value.success && typeof value.switch_state !== 'boolean') ||
        (!value.success && typeof value.error !== 'string')) return failure('invalid_multi_ack');
    return { ok: true, revision: 1.1, legacy: false, value };
}

function validateState(value, info) {
    if (!isObject(value)) return failure('invalid_state');
    if (value.schema_version === undefined || value.schema_version === 1) {
        if (typeof value.switch_state !== 'boolean') return failure('invalid_legacy_state');
        return { ok: true, revision: 1, legacy: true, value };
    }
    if (value.schema_version !== MULTI_CHANNEL_SCHEMA || !info || info.legacy ||
        typeof value.boot_id !== 'string' || !Number.isSafeInteger(value.state_seq) || value.state_seq < 0 ||
        !isObject(value.switches)) return failure('invalid_multi_state');
    const allowed = new Set(idsOf(info.value, 'switches'));
    for (const [id, state] of Object.entries(value.switches)) {
        if (!allowed.has(id) || typeof state !== 'boolean') return failure('unknown_or_invalid_switch_state');
    }
    return { ok: true, revision: 1.1, legacy: false, value };
}

module.exports = { MULTI_CHANNEL_SCHEMA, validateInfo, validateTelemetry, validateCommand, validateAck, validateState };
