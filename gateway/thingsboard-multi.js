const { validateTelemetry, validateState, validateCommand } = require('./mqtt-contract');

function connect(node) {
    return { topic: 'v1/gateway/connect', payload: { device: node.info.device_id, type: node.info.device_type } };
}

function attributes(node, roomId) {
    const { info } = node;
    return { topic: 'v1/gateway/attributes', payload: { [info.device_id]: {
        device_type: info.device_type,
        hardware_revision: info.hardware_revision,
        firmware_version: info.firmware_version,
        capability_revision: info.capability_revision,
        connection_type: info.connection_type,
        parent_id: info.parent_id ?? null,
        room_id: roomId,
        capabilities: info.capabilities,
    } } };
}

function telemetry(node, timestamp, sample) {
    const checked = validateTelemetry(sample, { legacy: false, value: node.info });
    if (!checked.ok) return checked;
    const values = {};
    for (const [id, reading] of Object.entries(sample.sensors)) {
        values[`${id}_quality`] = reading.quality;
        if (reading.quality === 'valid') values[`${id}_value`] = reading.value;
    }
    return { ok: true, topic: 'v1/gateway/telemetry', payload: { [node.info.device_id]: [{ ts: timestamp, values }] } };
}

function stateTelemetry(node, timestamp, value) {
    const checked = validateState(value, { legacy: false, value: node.info });
    if (!checked.ok) return checked;
    const values = Object.fromEntries(Object.entries(value.switches).map(([id, state]) => [`${id}_state`, state]));
    return { ok: true, topic: 'v1/gateway/telemetry', payload: { [node.info.device_id]: [{ ts: timestamp, values }] } };
}

function rpcCommand(node, request) {
    const id = request?.data?.id;
    if (request?.device !== node.info.device_id || !Number.isSafeInteger(id) ||
        request.data.method !== 'setSwitch' || !request.data.params || typeof request.data.params !== 'object') {
        return { ok: false, error: 'invalid_rpc' };
    }
    const payload = {
        schema_version: '1.1',
        request_id: `tb-${request.device}-${id}`,
        action: 'set_switch',
        channel_id: request.data.params.channel_id,
        value: request.data.params.value,
        source: 'thingsboard_rpc',
    };
    const checked = validateCommand(payload, { legacy: false, value: node.info });
    return checked.ok ? { ok: true, deviceId: request.device, rpcId: id, payload } : checked;
}

function rpcResponse(deviceId, rpcId, result) {
    return { topic: 'v1/gateway/rpc', payload: { device: deviceId, id: rpcId, data: result } };
}

module.exports = { connect, attributes, telemetry, stateTelemetry, rpcCommand, rpcResponse };
