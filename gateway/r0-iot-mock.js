const { validateInfo, validateTelemetry, validateCommand, validateAck, validateState } = require('./mqtt-contract');
const { isDeepStrictEqual } = require('node:util');

function createMock(fixtures = require('./r0-iot-fixtures')) {
    const registry = new Map();
    const clients = new Map();
    const childLinks = new Map();
    const pending = new Map();
    const switchStates = new Map();
    const channelPresence = new Map();
    const events = [];

    for (const fixture of fixtures) {
        const info = fixture.info;
        const parsed = validateInfo(info.device_id, info);
        if (!parsed.ok || parsed.legacy || registry.has(info.device_id)) {
            throw new Error(`invalid_or_duplicate_mock_node:${info.device_id}`);
        }
        registry.set(info.device_id, {
            info, children: fixture.children ?? [], roomId: fixture.roomId ?? 'UNASSIGNED',
            roomName: fixture.roomName ?? 'Unassigned',
            displayName: fixture.displayName ?? info.device_id, status: 'unknown',
        });
        switchStates.set(info.device_id, new Map(info.capabilities.switches.map(channel => [channel.id, false])));
        channelPresence.set(info.device_id, new Map());
        const presence = channelPresence.get(info.device_id);
        const declaredChannels = [
            ...info.capabilities.switches.map(channel => ({ id: channel.id, expected: 'switch' })),
            ...info.capabilities.sensors.map(channel => ({ id: channel.id, expected: channel.type })),
            ...info.capabilities.energy.map(channel => ({ id: channel.id, expected: channel.type })),
        ];
        for (const channel of declaredChannels) {
            presence.set(channel.id, {
                ...(info.channel_presence?.[channel.id] ?? { present: null, detected_kind: null }),
                expected_kind: channel.expected,
            });
        }
    }

    for (const [id, entry] of registry) {
        const { info } = entry;
        if (info.connection_type === 'direct') clients.set(id, { clientId: `mock-${id}`, online: true });
        else {
            const parent = registry.get(info.parent_id);
            if (!parent || parent.info.connection_type !== 'direct' || !parent.children?.includes(id)) {
                throw new Error(`invalid_parent_mapping:${id}`);
            }
            childLinks.set(id, true);
        }
    }
    for (const [id, entry] of registry) {
        for (const childId of entry.children ?? []) {
            if (registry.get(childId)?.info.parent_id !== id) throw new Error(`invalid_child_mapping:${id}:${childId}`);
        }
    }

    function reachable(id) {
        const entry = registry.get(id);
        if (!entry) return false;
        if (entry.info.connection_type === 'direct') return clients.get(id).online;
        return clients.get(entry.info.parent_id).online && childLinks.get(id) === true;
    }

    function setMqttOnline(id, online) {
        const client = clients.get(id);
        if (!client) throw new Error(`not_a_direct_mqtt_client:${id}`);
        client.online = Boolean(online);
    }

    function setChildLinkOnline(id, online) {
        if (!childLinks.has(id)) throw new Error(`not_a_child_node:${id}`);
        childLinks.set(id, Boolean(online));
    }

    function observeInfo(id, value) {
        const entry = registry.get(id);
        if (!entry) return { ok: false, error: 'unknown_device' };
        const checked = validateInfo(id, value);
        if (!checked.ok || checked.legacy) return checked.ok ? { ok: false, error: 'legacy_discovery_not_supported' } : checked;
        if (value.connection_type !== entry.info.connection_type || value.parent_id !== entry.info.parent_id ||
            value.capability_revision !== entry.info.capability_revision ||
            !isDeepStrictEqual(value.capabilities, entry.info.capabilities)) {
            return { ok: false, error: 'capability_change_requires_approval' };
        }
        const expectedTypes = new Map([
            ...entry.info.capabilities.switches.map(channel => [channel.id, 'switch']),
            ...entry.info.capabilities.sensors.map(channel => [channel.id, channel.type]),
            ...entry.info.capabilities.energy.map(channel => [channel.id, channel.type]),
        ]);
        for (const [channelId, presence] of Object.entries(value.channel_presence ?? {})) {
            if (presence.present && !expectedTypes.has(channelId)) return { ok: false, error: 'unknown_channel' };
            channelPresence.get(id).set(channelId, { ...presence, expected_kind: expectedTypes.get(channelId) });
        }
        entry.info = { ...entry.info, hardware_revision: value.hardware_revision, firmware_version: value.firmware_version };
        return { ok: true, deviceId: id, capabilityRevision: entry.info.capability_revision };
    }

    function publish(sourceId, topic, payload) {
        const match = /^home\/([A-Za-z0-9_-]{1,32})\/(info|telemetry|state|status|ack)$/.exec(topic);
        if (!match || !registry.has(sourceId)) return { ok: false, error: 'unknown_source_or_topic' };
        const [, targetId] = match;
        const target = registry.get(targetId);
        if (!target) return { ok: false, error: 'identity_route_mismatch' };
        const expectedSource = target.info.connection_type === 'indirect' ? target.info.parent_id : targetId;
        if (sourceId !== expectedSource) return { ok: false, error: 'identity_route_mismatch' };
        if (!reachable(targetId)) return { ok: false, error: target.info.connection_type === 'indirect' ? 'child_unreachable' : 'node_unreachable' };
        if (target.info.connection_type === 'indirect' && sourceId !== targetId && !childLinks.get(targetId)) {
            return { ok: false, error: 'child_unreachable' };
        }
        const kind = match[2];
        if (kind === 'ack') return acknowledge(targetId, sourceId, payload);
        if (match[2] === 'info') {
            const discovered = observeInfo(targetId, payload);
            if (!discovered.ok) return discovered;
        }
        if (kind === 'telemetry') {
            const checked = validateTelemetry(payload, { legacy: false, value: target.info });
            if (!checked.ok) return checked;
        }
        if (kind === 'state') {
            const checked = validateState(payload, { legacy: false, value: target.info });
            if (!checked.ok) return checked;
            for (const [channelId, state] of Object.entries(payload.switches)) switchStates.get(targetId).set(channelId, state);
        }
        if (kind === 'status' && (!payload || typeof payload.online !== 'boolean')) return { ok: false, error: 'invalid_status' };
        events.push({ direction: 'uplink', topic, logicalDeviceId: targetId, sourceId, payload: structuredClone(payload) });
        return { ok: true, logicalDeviceId: targetId };
    }

    function command(deviceId, payload) {
        const entry = registry.get(deviceId);
        if (!entry) return { ok: false, error: 'unknown_device' };
        const checked = validateCommand(payload, { legacy: false, value: entry.info });
        if (!checked.ok) return checked;
        if (payload.schema_version !== '1.1') return { ok: false, error: 'mock_requires_multi_channel' };
        if (pending.has(payload.request_id)) return { ok: false, error: 'duplicate_request' };
        const presence = channelPresence.get(deviceId).get(payload.channel_id);
        if (presence?.present !== true || presence.detected_kind !== presence.expected_kind) return { ok: false, error: 'channel_unavailable' };
        if (!reachable(deviceId)) return { ok: false, error: 'unreachable' };
        const parentId = entry.info.connection_type === 'indirect' ? entry.info.parent_id : undefined;
        const dispatch = {
            direction: 'downlink', logicalDeviceId: deviceId, parentId,
            mqttClientId: entry.info.connection_type === 'direct' ? clients.get(deviceId).clientId : clients.get(parentId).clientId,
            payload: structuredClone(payload),
        };
        pending.set(payload.request_id, { deviceId, channelId: payload.channel_id, value: payload.value });
        events.push(dispatch);
        return { ok: true, dispatch };
    }

    function acknowledge(deviceId, sourceId, payload) {
        const entry = registry.get(deviceId);
        if (!entry) return { ok: false, error: 'unknown_device' };
        const expectedSource = entry.info.connection_type === 'indirect' ? entry.info.parent_id : deviceId;
        if (sourceId !== expectedSource || !reachable(deviceId)) return { ok: false, error: 'identity_route_mismatch' };
        const checked = validateAck(payload, { legacy: false, value: entry.info });
        if (!checked.ok || payload.schema_version !== '1.1') return checked.ok ? { ok: false, error: 'mock_requires_multi_channel' } : checked;
        const request = pending.get(payload.request_id);
        if (!request || request.deviceId !== deviceId || request.channelId !== payload.channel_id ||
            (payload.success && payload.switch_state !== request.value)) return { ok: false, error: 'unmatched_ack' };
        pending.delete(payload.request_id);
        if (payload.success) switchStates.get(deviceId).set(payload.channel_id, payload.switch_state);
        const result = { direction: 'ack', logicalDeviceId: deviceId, sourceId, payload: structuredClone(payload) };
        events.push(result);
        return { ok: true, result };
    }

    function status(id) {
        const entry = registry.get(id);
        if (!entry) return 'unknown';
        if (entry.info.connection_type === 'direct') return clients.get(id).online ? 'online' : 'offline';
        if (!clients.get(entry.info.parent_id).online || !childLinks.get(id)) return 'unreachable';
        return 'online';
    }

    function snapshot() {
        const rooms = new Map();
        let direct = 0;
        let child = 0;
        let switchCount = 0;
        let sensorCount = 0;
        let energyCount = 0;
        for (const [id, entry] of registry) {
            const info = entry.info;
            const nodeStatus = status(id);
            const roomId = entry.roomId;
            if (!rooms.has(roomId)) rooms.set(roomId, { id: roomId, name: entry.roomName, nodes: [] });
            if (info.connection_type === 'direct') direct += 1; else child += 1;
            switchCount += info.capabilities.switches.length;
            sensorCount += info.capabilities.sensors.length;
            energyCount += info.capabilities.energy.length;
            rooms.get(roomId).nodes.push({
                id, name: entry.displayName, status: nodeStatus,
                connectionType: info.connection_type, parentId: info.parent_id,
                hardwareRevision: info.hardware_revision, firmwareVersion: info.firmware_version,
                capabilityRevision: info.capability_revision,
                channels: [
                    ...info.capabilities.switches.map(channel => ({ ...channel, kind: 'switch', state: switchStates.get(id).get(channel.id), ...presenceView(channelPresence.get(id).get(channel.id)) })),
                    ...info.capabilities.sensors.map(channel => ({ ...channel, kind: 'sensor', value: null, quality: 'unavailable', ...presenceView(channelPresence.get(id).get(channel.id)) })),
                    ...info.capabilities.energy.map(channel => ({ ...channel, kind: 'energy', value: null, quality: 'unavailable', ...presenceView(channelPresence.get(id).get(channel.id)) })),
                ],
            });
        }
        const nodes = [...rooms.values()].flatMap(room => room.nodes);
        return {
            mode: 'MOCK', totals: {
                nodes: registry.size, direct, child, mqttClients: clients.size,
                switches: switchCount, sensors: sensorCount, energy: energyCount,
                online: nodes.filter(node => node.status === 'online').length,
                unreachable: nodes.filter(node => node.status === 'unreachable' || node.status === 'offline').length,
            }, rooms: [...rooms.values()],
        };
    }

    function presenceView(presence = {}) {
        const present = presence.present;
        const detectedKind = presence.detected_kind ?? null;
        const expectedKind = presence.expected_kind ?? null;
        return {
            present,
            detectedKind,
            expectedKind,
            presenceStatus: present === false ? 'unplugged' : present !== true ? 'unknown' :
                detectedKind === expectedKind ? 'connected' : 'type_mismatch',
        };
    }

    return {
        registry, clients, events, publish, command, acknowledge, observeInfo, snapshot,
        setMqttOnline, setChildLinkOnline, status,
    };
}

module.exports = { createMock };
