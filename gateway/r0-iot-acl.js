function authorize(principal, action, topic, registry) {
    if (!['publish', 'subscribe'].includes(action)) return false;
    const match = /^home\/([A-Za-z0-9_-]{1,32})\/(info|telemetry|state|status|ack|cmd|ota\/cmd|ota\/status)$/.exec(topic);
    if (!match) return false;
    const [, deviceId, kind] = match;
    const entry = registry.get(deviceId);
    if (!entry) return false;
    if (principal === 'gateway') {
        if (kind === 'ota/cmd') return action === 'publish' && entry.info.connection_type === 'direct';
        if (kind === 'ota/status') return action === 'subscribe' && entry.info.connection_type === 'direct';
        return action === 'publish' ? kind === 'cmd' :
            ['info', 'telemetry', 'state', 'status', 'ack'].includes(kind);
    }
    const source = registry.get(principal);
    if (!source || source.info.connection_type !== 'direct') return false;
    const owns = principal === deviceId;
    const forwardsChild = entry.info.connection_type === 'indirect' && entry.info.parent_id === principal;
    if (!owns && !forwardsChild) return false;
    if (action === 'publish') return ['info', 'telemetry', 'state', 'status', 'ack'].includes(kind) || (owns && kind === 'ota/status');
    return kind === 'cmd' || (owns && kind === 'ota/cmd');
}

module.exports = { authorize };
