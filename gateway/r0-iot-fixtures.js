// Replace these mock identities and capabilities only with inventory approved by the team.
module.exports = [
    {
        roomId: 'MOCK_ROOM_A', roomName: 'Demo Zone A (MOCK)', displayName: 'Demo Switch Node',
        info: {
            schema_version: '1.1', device_id: 'NODE01', capability_revision: 1,
            device_type: 'switch_board', hardware_revision: 'MOCK', firmware_version: 'mock-0.1',
            connection_type: 'direct',
            channel_presence: { SW01: { present: true, detected_kind: 'switch' } },
            capabilities: { switches: [{ id: 'SW01', name: 'Switch 1' }], sensors: [], energy: [] },
        },
    },
    {
        roomId: 'MOCK_ROOM_A', roomName: 'Demo Zone A (MOCK)', displayName: 'Demo Parent Node',
        info: {
            schema_version: '1.1', device_id: 'NODE02', capability_revision: 1,
            device_type: 'mixed_board', hardware_revision: 'MOCK', firmware_version: 'mock-0.1',
            connection_type: 'direct',
            channel_presence: {
                SW01: { present: true, detected_kind: 'switch' },
                TEMP01: { present: true, detected_kind: 'temperature' },
            },
            capabilities: {
                switches: [{ id: 'SW01', name: 'Switch 1' }],
                sensors: [{ id: 'TEMP01', type: 'temperature', unit: '°C' }], energy: [],
            },
        },
        children: ['NODE04'],
    },
    {
        roomId: 'MOCK_ROOM_B', roomName: 'Demo Zone B (MOCK)', displayName: 'Demo Sensor Node',
        info: {
            schema_version: '1.1', device_id: 'NODE03', capability_revision: 1,
            device_type: 'sensor_board', hardware_revision: 'MOCK', firmware_version: 'mock-0.1',
            connection_type: 'direct',
            channel_presence: { LDR01: { present: true, detected_kind: 'light' } },
            capabilities: { switches: [], sensors: [{ id: 'LDR01', type: 'light', unit: 'raw' }], energy: [] },
        },
    },
    {
        roomId: 'MOCK_ROOM_A', roomName: 'Demo Zone A (MOCK)', displayName: 'Demo Child Node',
        info: {
            schema_version: '1.1', device_id: 'NODE04', capability_revision: 1,
            device_type: 'mixed_board', hardware_revision: 'MOCK', firmware_version: 'mock-0.1',
            connection_type: 'indirect', parent_id: 'NODE02',
            channel_presence: {
                SW01: { present: false, detected_kind: null },
                SW02: { present: true, detected_kind: 'switch' },
                HUM01: { present: true, detected_kind: 'humidity' },
            },
            capabilities: {
                switches: [{ id: 'SW01', name: 'Switch 1' }, { id: 'SW02', name: 'Switch 2' }],
                sensors: [{ id: 'HUM01', type: 'humidity', unit: '%RH' }], energy: [],
            },
        },
    },
];
