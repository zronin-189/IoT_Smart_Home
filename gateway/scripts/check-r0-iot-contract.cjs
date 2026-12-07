const assert = require('node:assert/strict');
const contract = require('../mqtt-contract');

const info = {
    schema_version: '1.1',
    device_id: 'NODE04',
    capability_revision: 1,
    device_type: 'mixed_board',
    hardware_revision: 'MOCK',
    firmware_version: 'mock-0.1',
    connection_type: 'indirect',
    parent_id: 'NODE02',
    capabilities: {
        switches: [{ id: 'SW01', name: 'Switch 1' }, { id: 'SW02', name: 'Switch 2' }],
        sensors: [{ id: 'TEMP01', type: 'temperature', unit: '°C' }, { id: 'HUM01', type: 'humidity', unit: '%RH' }],
        energy: [],
    },
};
const telemetry = {
    schema_version: '1.1', boot_id: 'boot-01', seq: 42, simulated: true,
    sensors: { TEMP01: { value: 28.5, quality: 'valid' }, HUM01: { value: null, quality: 'invalid' } },
};
const command = { schema_version: '1.1', request_id: 'cmd-0042', action: 'set_switch', channel_id: 'SW02', value: true, source: 'local_dashboard' };
const ack = { schema_version: '1.1', request_id: 'cmd-0042', channel_id: 'SW02', success: true, switch_state: true };
const state = { schema_version: '1.1', boot_id: 'boot-01', state_seq: 7, switches: { SW01: false, SW02: true }, request_id: 'cmd-0042' };
const legacyInfo = { schema_version: 1, device_type: 'smart_switch', hardware_id: 'esp32s3-n16r8', firmware_version: '1.3.0', mock: true };
const legacyTelemetry = { schema_version: 1, seq: 9, temperature: 25, humidity: 50, power: 10, rssi: -55, uptime_s: 12, simulated: true };

const acceptedInfo = contract.validateInfo('NODE04', info);
assert.equal(acceptedInfo.ok, true);
assert.equal(contract.validateInfo('NODE04', {
    ...info,
    channel_presence: { SW01: { present: false, detected_kind: null } },
}).ok, true);
assert.equal(contract.validateInfo('NODE04', {
    ...info,
    channel_presence: { UNKNOWN: { present: true, detected_kind: 'switch' } },
}).error, 'invalid_channel_presence');
assert.equal(contract.validateInfo('NODE04', {
    ...info,
    channel_presence: { SW01: { present: false, detected_kind: 'switch' } },
}).error, 'invalid_channel_presence');
assert.equal(contract.validateTelemetry(telemetry, acceptedInfo).ok, true);
assert.equal(contract.validateCommand(command, acceptedInfo).ok, true);
assert.equal(contract.validateAck(ack, acceptedInfo).ok, true);
assert.equal(contract.validateState(state, acceptedInfo).ok, true);

assert.equal(contract.validateInfo('NODE04', { ...info, device_id: 'NODE03' }).ok, false);
assert.equal(contract.validateInfo('NODE04', { ...info, parent_id: 'NODE04' }).ok, false);
assert.equal(contract.validateInfo('NODE04', { ...info, capabilities: { ...info.capabilities, energy: [{ id: 'SW01', type: 'power' }] } }).error, 'duplicate_channel');
assert.equal(contract.validateTelemetry({ ...telemetry, sensors: { UNKNOWN: { value: 1, quality: 'valid' } } }, acceptedInfo).ok, false);
assert.equal(contract.validateTelemetry({ ...telemetry, sensors: { TEMP01: { value: 0, quality: 'invalid' } } }, acceptedInfo).ok, false);
assert.equal(contract.validateCommand({ ...command, channel_id: 'UNKNOWN' }, acceptedInfo).ok, false);
assert.equal(contract.validateCommand({ ...command, channel_id: undefined }, acceptedInfo).ok, false);
assert.equal(contract.validateAck({ ...ack, channel_id: 'UNKNOWN' }, acceptedInfo).ok, false);
assert.equal(contract.validateState({ ...state, switches: { UNKNOWN: true } }, acceptedInfo).ok, false);

assert.equal(contract.validateInfo('SW01', legacyInfo).ok, true);
assert.equal(contract.validateTelemetry(legacyTelemetry).ok, true);
assert.equal(contract.validateCommand({ request_id: 'legacy-1', action: 'set_switch', value: false }).ok, true);
assert.equal(contract.validateAck({ request_id: 'legacy-1', success: true, switch_state: false }).ok, true);
assert.equal(contract.validateState({ switch_state: false }).ok, true);
assert.equal(contract.validateTelemetry({ ...legacyTelemetry, temperature: null }).ok, false);

console.log('PASS: draft multi-channel v1.1 contract validation, invalid channel rejection, and legacy v1 compatibility');
