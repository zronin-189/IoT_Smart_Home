#include <atomic>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <DHTesp.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include "../common/slot_mqtt.h"
#include "../common/wifi_profiles.h"
#include "../common/switch_target.h"
#include "../common/heartbeat_clock.h"

HeartbeatClock gatewayHeartbeat;

constexpr uint32_t kEspNowOfflineAfterMs = 23000;
constexpr uint32_t kParentStatusIntervalMs = 5000;
constexpr char kFirmwareVersion[] = "v1.1.0";
constexpr char kOtaDemoMode[] = "status-only";
constexpr char kOtaDemoTransport[] = "wifi";

// ================= 1. CẤU HÌNH WI-FI NHÀ & WI-FI DỰ PHÒNG (AP) =================
#define AP_WIFI_SSID        "SmartHome_Master"
#include "secrets.local.h"
// Kênh ESP-NOW (Khớp với ESPNOW_CHANNEL = 1 trên các board con)
#define ESPNOW_CHANNEL      1

// ================= 2. CẤU HÌNH OLED SH1106 (128x64 I2C) =================
#define OLED_SDA            8
#define OLED_SCL            9
#define SCREEN_WIDTH        128
#define SCREEN_HEIGHT       64
#define OLED_RESET          -1

Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
bool oledReady = false;

uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
WebServer server(80);
slot_mqtt::Runtime mqttRuntime;
WifiProfiles wifiProfiles;
network_config::Config homeNetwork;
bool homeNetworkConfigured = false;
bool localApActive = false;
uint8_t espNowChannel = ESPNOW_CHANNEL;
uint32_t mqttTelemetrySeq = 0;

// ================= 3. CẤU HÌNH 2 CỔNG MODULE TRỰC TIẾP TRÊN ESP32-S3 =================
enum ModuleType {
  MOD_NONE = 0,
  MOD_SWITCH_LIGHT,  // Công tắc đèn (500 - 900)
  MOD_SWITCH_FAN,    // Công tắc quạt (1000 - 1400)
  MOD_DHT11          // Cảm biến DHT11 (1500 - 1900)
};

struct LocalPortConfig {
  const char* name;
  uint8_t pinID;
  uint8_t pinStatus;
  uint8_t pinControl;
  ModuleType currentType;
  ModuleType pendingType;
  unsigned long plugTime;
  bool isOn;
  DHTesp* dht;
  float lastTemp;
  float lastHumi;
  String lastErr;
  bool hasDhtSample;
};

// Cổng 1: ID = GPIO 4, Trạng thái = GPIO 15, Điều khiển = GPIO 16
// Cổng 2: ID = GPIO 5, Trạng thái = GPIO 17, Điều khiển = GPIO 18
LocalPortConfig localPorts[2] = {
  {"Cong 1", 4, 15, 16, MOD_NONE, MOD_NONE, 0, false, nullptr, 0, 0, "", false},
  {"Cong 2", 5, 17, 18, MOD_NONE, MOD_NONE, 0, false, nullptr, 0, 0, "", false}
};

// ================= 4. CẤU TRÚC LƯU TRỮ TRẠNG THÁI CÁC NODE CON =================
struct PortData {
  String mod = "NONE";
  int cmd = 0;
  int opto = 0;
  float temp = 0;
  float humi = 0;
  String err = "";
  bool hasDhtSample = false;
};

struct NodeData {
  String name = "";
  String firmwareVersion = "unknown";
  String otaDemoMode = "status-only";
  String otaDemoTransport = "espnow-via-s3";
  unsigned long lastSeen = 0;
  PortData ports[2];
};

NodeData nodes[10];
int nodeCount = 0;

int getOrAddNode(String name) {
  for (int i = 0; i < nodeCount; i++) {
    if (nodes[i].name == name) return i;
  }
  if (nodeCount < 10) {
    nodes[nodeCount].name = name;
    nodeCount++;
    return nodeCount - 1;
  }
  return -1;
}

void cleanupOfflineNodes() {
  unsigned long now = millis();
  int writeIdx = 0;
  for (int readIdx = 0; readIdx < nodeCount; readIdx++) {
    if (now - nodes[readIdx].lastSeen <= 30000) {
      if (writeIdx != readIdx) {
        nodes[writeIdx] = nodes[readIdx];
      }
      writeIdx++;
    }
  }
  nodeCount = writeIdx;
}

int getActiveNodeCount() {
  unsigned long now = millis();
  int active = 0;
  for (int i = 0; i < nodeCount; i++) {
    if (now - nodes[i].lastSeen <= kEspNowOfflineAfterMs) {
      active++;
    }
  }
  return active;
}

// ================= 5. HIỂN THỊ CHUẨN CHO OLED SH1106 =================
void updateOLED() {
  if (!oledReady) return;

  bool isHomeConnected = (WiFi.status() == WL_CONNECTED);
  int activeNodes = getActiveNodeCount();

  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);

  // --- Vùng trên (y = 0..15): Tiêu đề ---
  display.setTextSize(1);
  display.setCursor(10, 3);
  display.println("ESP32-S3 MASTER HUB");
  display.drawLine(0, 15, 127, 15, SH110X_WHITE);

  // --- Vùng dưới (y = 18..63): Trạng thái Wi-Fi & Số Node con ---
  display.setCursor(0, 19);
  if (isHomeConnected) {
    display.println("WiFi: DA KET NOI");
    display.setCursor(0, 29);
    display.printf("IP: %s", WiFi.localIP().toString().c_str());
  } else {
    display.println("WiFi: PHAT AP NOI BO");
    display.setCursor(0, 29);
    display.printf("IP: %s", WiFi.softAPIP().toString().c_str());
  }

  display.drawLine(0, 39, 127, 39, SH110X_WHITE);

  // Hiển thị số Node ESP con đang kết nối
  display.setCursor(0, 45);
  display.print("Node ESP con:");
  display.setTextSize(2);
  display.setCursor(88, 42);
  display.print(activeNodes);

  // Dòng phụ cuối cùng (y = 56): Trạng thái 2 cổng trực tiếp trên ESP32-S3
  display.setTextSize(1);
  display.setCursor(0, 56);
  const char* m1 = (localPorts[0].currentType == MOD_NONE) ? "--" :
                   (localPorts[0].currentType == MOD_SWITCH_LIGHT) ? "Den" :
                   (localPorts[0].currentType == MOD_SWITCH_FAN) ? "Quat" : "DHT";
  const char* m2 = (localPorts[1].currentType == MOD_NONE) ? "--" :
                   (localPorts[1].currentType == MOD_SWITCH_LIGHT) ? "Den" :
                   (localPorts[1].currentType == MOD_SWITCH_FAN) ? "Quat" : "DHT";
  display.printf("C1:%s C2:%s", m1, m2);

  display.display();
}

// ================= 6. XỬ LÝ 2 CỔNG MODULE TRỰC TIẾP TRÊN BOARD CHỦ =================
int readSmoothADC(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < 16; i++) {
    sum += analogRead(pin);
    delayMicroseconds(100);
  }
  return sum / 16;
}

ModuleType detectModule(int adc) {
  if (adc >= 0 && adc < 500) return MOD_NONE;
  if (adc >= 500 && adc <= 900) return MOD_SWITCH_LIGHT;
  if (adc >= 1000 && adc <= 1400) return MOD_SWITCH_FAN;
  if (adc >= 1500 && adc <= 1900) return MOD_DHT11;
  return MOD_NONE;
}

void configureLocalPort(int idx, ModuleType newType) {
  if (localPorts[idx].currentType == newType) return;

  if (localPorts[idx].dht != nullptr) {
    delete localPorts[idx].dht;
    localPorts[idx].dht = nullptr;
  }

  localPorts[idx].currentType = newType;
  localPorts[idx].plugTime = millis();
  localPorts[idx].isOn = false;
  localPorts[idx].lastErr = "";
  localPorts[idx].hasDhtSample = false;

  switch (newType) {
    case MOD_NONE:
      pinMode(localPorts[idx].pinStatus, INPUT);
      pinMode(localPorts[idx].pinControl, INPUT);
      break;

    case MOD_SWITCH_LIGHT:
    case MOD_SWITCH_FAN:
      pinMode(localPorts[idx].pinStatus, INPUT_PULLUP);
      pinMode(localPorts[idx].pinControl, OUTPUT);
      digitalWrite(localPorts[idx].pinControl, LOW);
      break;

    case MOD_DHT11:
      pinMode(localPorts[idx].pinStatus, OUTPUT);
      digitalWrite(localPorts[idx].pinStatus, HIGH);
      localPorts[idx].dht = new DHTesp();
      localPorts[idx].dht->setup(localPorts[idx].pinControl, DHTesp::DHT11);
      break;
  }
}

void scanAndReadLocalPorts() {
  static unsigned long lastScan = 0;
  static unsigned long lastDhtRead = 0;
  unsigned long now = millis();

  if (now - lastScan >= 300) {
    lastScan = now;
    for (int i = 0; i < 2; i++) {
      int adc = readSmoothADC(localPorts[i].pinID);
      ModuleType detected = detectModule(adc);
      if (detected == localPorts[i].pendingType) {
        configureLocalPort(i, detected);
      } else {
        localPorts[i].pendingType = detected;
      }
    }
  }

  if (now - lastDhtRead >= 2000) {
    lastDhtRead = now;
    for (int i = 0; i < 2; i++) {
      if (localPorts[i].currentType == MOD_DHT11) {
        if (now - localPorts[i].plugTime >= 2000 && localPorts[i].dht != nullptr) {
          TempAndHumidity data = localPorts[i].dht->getTempAndHumidity();
          if (localPorts[i].dht->getStatus() == 0) {
            localPorts[i].lastTemp = round(data.temperature * 10) / 10.0;
            localPorts[i].lastHumi = round(data.humidity * 10) / 10.0;
            localPorts[i].lastErr = "";
            localPorts[i].hasDhtSample = true;
          } else {
            localPorts[i].lastErr = localPorts[i].dht->getStatusString();
            localPorts[i].hasDhtSample = false;
          }
        } else {
          localPorts[i].lastErr = "BOOTING";
          localPorts[i].hasDhtSample = false;
        }
      }
    }
  }
}

// ================= 7. GIAO DIỆN WEB TỰ CẬP NHẬT & ĐỒNG BỘ 30S =================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Smart Home Mesh Control</title>
  <style>
    * { box-sizing: border-box; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }
    body { margin: 0; padding: 16px; background: #0f172a; color: #f8fafc; }
    h2 { text-align: center; margin: 8px 0 4px; color: #38bdf8; font-size: 22px; }
    .sub { text-align: center; font-size: 13px; color: #94a3b8; margin-bottom: 14px; }
    .container { max-width: 600px; margin: 0 auto; }
    .stats-bar { background: #1e293b; border: 1px solid #334155; border-radius: 12px; padding: 12px 16px; margin-bottom: 16px; display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap; gap: 8px; }
    .node-counter { font-size: 15px; font-weight: 700; color: #34d399; }
    .sync-info { font-size: 12px; color: #94a3b8; display: flex; align-items: center; gap: 8px; }
    .btn-sync { background: #0284c7; color: #fff; border: none; padding: 5px 10px; border-radius: 6px; font-size: 12px; font-weight: 600; cursor: pointer; }
    .node-box { background: #1e293b; border-radius: 14px; padding: 14px; margin-bottom: 16px; border: 1px solid #334155; }
    #diagnostics summary { cursor: pointer; font-weight: 600; }
    .diagnostic-list { list-style: none; padding: 0; margin: 10px 0 0; font-size: 13px; }
    .diagnostic-list li + li { margin-top: 6px; }
    .diagnostic-details { color: #cbd5e1; font-size: 12px; }
    .diagnostic-details p, .diagnostic-details ul, .diagnostic-details ol { margin: 6px 0; }
    .node-box.master { border-color: #0284c7; }
    .node-title { font-weight: 700; font-size: 16px; color: #e2e8f0; margin-bottom: 10px; display: flex; justify-content: space-between; align-items: center; }
    .node-meta { font-size: 12px; color: #94a3b8; margin-bottom: 8px; padding: 6px 10px; background: #0f172a; border-radius: 8px; }
    .loss-ok { color: #34d399; font-weight: 600; }
    .loss-warn { color: #fbbf24; font-weight: 600; }
    .loss-bad { color: #f87171; font-weight: 600; }
    .badge-online { font-size: 11px; background: #065f46; color: #34d399; padding: 3px 8px; border-radius: 20px; }
    .badge-master { font-size: 11px; background: #0369a1; color: #bae6fd; padding: 3px 8px; border-radius: 20px; }
    .mod-card { background: #0f172a; border-radius: 10px; padding: 14px; margin-top: 10px; border-left: 4px solid #38bdf8; display: flex; justify-content: space-between; align-items: center; }
    .mod-card.light { border-left-color: #eab308; }
    .mod-card.fan { border-left-color: #06b6d4; }
    .mod-card.dht { border-left-color: #f97316; }
    .mod-info h4 { margin: 0 0 4px; font-size: 15px; color: #f1f5f9; }
    .mod-info p { margin: 0; font-size: 13px; color: #94a3b8; }
    .no-mod-note { font-size: 13px; color: #64748b; font-style: italic; padding: 8px 4px 2px; }
    .btn { border: none; padding: 10px 18px; border-radius: 8px; font-weight: 700; font-size: 14px; cursor: pointer; transition: 0.2s; min-width: 84px; }
    .btn-on { background: #22c55e; color: #052e16; box-shadow: 0 0 12px rgba(34,197,94,0.4); }
    .btn-off { background: #334155; color: #cbd5e1; }
    .val-big { font-size: 18px; font-weight: 700; color: #fbbf24; }
    .empty-msg { text-align: center; padding: 40px 20px; color: #64748b; background: #1e293b; border-radius: 14px; border: 1px dashed #334155; }
    .mod-card.empty { border-left-color: #64748b; }
    .charts { background: #1e293b; border: 1px solid #334155; border-radius: 14px; padding: 14px; margin: 16px 0; }
    .charts[hidden] { display: none; }
    .charts h3 { margin: 0 0 4px; color: #e2e8f0; font-size: 17px; }
    .chart-hint { color: #94a3b8; font-size: 12px; margin: 0 0 12px; }
    .chart-grid { display: grid; grid-template-columns: 1fr; gap: 12px; }
    .chart-card { min-width: 0; background: #0f172a; border: 1px solid #334155; border-radius: 10px; padding: 10px; }
    .chart-title { font-size: 14px; font-weight: 700; margin-bottom: 6px; }
    .chart-card canvas { width: 100%; height: 190px; display: block; }
    .chart-legend { display: flex; flex-wrap: wrap; gap: 6px 12px; color: #cbd5e1; font-size: 11px; margin-top: 4px; }
    .legend-item { display: inline-flex; align-items: center; gap: 5px; }
    .legend-dot { width: 8px; height: 8px; border-radius: 50%; display: inline-block; }
    @media (min-width: 680px) { .chart-grid { grid-template-columns: 1fr 1fr; } }
  </style>
</head>
<body>
  <div class="container">
    <h2>HỆ THỐNG MODULE THÔNG MINH</h2>
    <div class="sub" id="net-status">Đang kết nối ESP32-S3...</div>

    <div class="stats-bar">
      <div class="node-counter" id="node-count">Số Node con đang có: 0</div>
      <div class="sync-info">
        <span id="countdown">Làm mới sau: 30s</span>
        <button class="btn-sync" onclick="fullSyncNow()">Cập nhật ngay</button>
      </div>
    </div>

    <details class="node-box" id="diagnostics">
      <summary>Chẩn đoán</summary>
      <ul class="diagnostic-list" id="diagnostic-boards"></ul>
      <p id="diagnostic-master" class="node-meta">Đang đọc số liệu…</p>
      <details class="diagnostic-details">
        <summary>Chi tiết và nhật ký</summary>
        <p id="diagnostic-status"></p>
        <p id="diagnostic-links"></p>
        <ul id="diagnostic-board-details"></ul>
        <ol id="diagnostic-events"></ol>
      </details>
    </details>
    <div id="dashboard"></div>
    <section class="charts" id="dht-charts" hidden>
      <h3>Đồ thị cảm biến DHT11</h3>
      <p class="chart-hint" id="chart-hint">Đang chờ mẫu cảm biến...</p>
      <div class="chart-grid">
        <article class="chart-card">
          <div class="chart-title">🌡️ Nhiệt độ (°C)</div>
          <canvas id="temperature-chart" role="img" aria-label="Đồ thị nhiệt độ DHT11"></canvas>
          <div class="chart-legend" id="temperature-legend"></div>
        </article>
        <article class="chart-card">
          <div class="chart-title">💧 Độ ẩm (%)</div>
          <canvas id="humidity-chart" role="img" aria-label="Đồ thị độ ẩm DHT11"></canvas>
          <div class="chart-legend" id="humidity-legend"></div>
        </article>
      </div>
    </section>
  </div>

  <script>
    let secLeft = 30;
    const MAX_CHART_POINTS = 60;
    const CHART_COLORS = ['#38bdf8', '#f97316', '#a78bfa', '#34d399', '#fbbf24', '#fb7185'];
    const chartHistory = new Map();

    function boardIdentity(name, isMaster = false) {
      if (isMaster) return { id: 'INDOOR_S3', label: 'Trong nhà · S3', icon: '🏠' };
      const known = {
        NODE_1: { id: 'INDOOR_ESP32', diagnosticId: 1, label: 'Trong nhà · ESP32', icon: '🏠' },
        NODE_2: { id: 'OUTDOOR_ESP32', diagnosticId: 2, label: 'Ngoài trời · ESP32', icon: '🌿' },
        OUTDOOR_ESP32: { id: 'OUTDOOR_ESP32', label: 'Ngoài trời · ESP32', icon: '🌿' },
        INDOOR_ESP32: { id: 'INDOOR_ESP32', label: 'Trong nhà · ESP32', icon: '🏠' },
        INDOOR_S3: { id: 'INDOOR_S3', label: 'Trong nhà · S3', icon: '🖥️' }
      };
      return known[name] || { id: name, label: name, icon: '📡' };
    }

    function portLabel(port) { return `J${Number(port) + 2}`; }

    function renderNodeStats(board) {
      if (!board || board.age_s == null) return '';
      const seconds = board.connected_sec;
      const duration = seconds < 60 ? `${seconds}s` : `${Math.floor(seconds / 60)}p ${seconds % 60}s`;
      const pct = board.loss_pct;
      const lossClass = pct === 0 ? 'loss-ok' : pct < 5 ? 'loss-warn' : 'loss-bad';
      const loss = pct == null ? 'Chưa đo' : `<span class="${lossClass}">${board.lost_packets} (${pct}%)</span>`;
      return `<div class="node-meta">Kết nối: <b>${duration}</b> · Rớt: <b>${board.disconnect_count}</b> lần · Nhận: <b>${board.rx_packets}</b> gói · Mất gói: ${loss}</div>`;
    }

    function collectDhtSamples(data) {
      const boards = [{ identity: boardIdentity('', true), ports: data.master_ports || [] }];
      (data.nodes || []).forEach(node => boards.push({ identity: boardIdentity(node.name), ports: node.ports || [] }));
      const active = new Set();
      const now = Date.now();
      boards.forEach(board => board.ports.forEach(port => {
        if (port.mod !== 'DHT11') return;
        const portId = portLabel(port.port);
        const key = `${board.identity.id}_${portId}`;
        active.add(key);
        if (port.sample !== true || port.err || !Number.isFinite(port.temp) || !Number.isFinite(port.humi)) return;
        let series = chartHistory.get(key);
        if (!series) {
          series = { label: `${board.identity.label} · ${portId}`, color: CHART_COLORS[chartHistory.size % CHART_COLORS.length], points: [] };
          chartHistory.set(key, series);
        }
        series.points.push({ time: now, temperature: port.temp, humidity: port.humi });
        if (series.points.length > MAX_CHART_POINTS) series.points.shift();
      }));
      for (const key of chartHistory.keys()) if (!active.has(key)) chartHistory.delete(key);
      return { activeCount: active.size, active };
    }

    function drawChart(canvasId, legendId, key, active) {
      const canvas = document.getElementById(canvasId);
      const ctx = canvas.getContext('2d');
      const width = Math.max(220, canvas.clientWidth);
      const height = 190;
      const ratio = window.devicePixelRatio || 1;
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
      ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
      ctx.clearRect(0, 0, width, height);

      const entries = [...chartHistory.entries()].filter(([id, series]) => active.has(id) && series.points.length);
      const values = entries.flatMap(([, series]) => series.points.map(point => point[key]));
      const left = 38, right = width - 10, top = 12, bottom = height - 25;
      ctx.font = '10px sans-serif';
      ctx.lineWidth = 1;
      for (let i = 0; i <= 4; i++) {
        const y = top + (bottom - top) * i / 4;
        ctx.strokeStyle = '#334155';
        ctx.beginPath(); ctx.moveTo(left, y); ctx.lineTo(right, y); ctx.stroke();
        let label = '';
        if (key === 'humidity') label = `${100 - i * 25}%`;
        else if (values.length) {
          const min = Math.min(...values), max = Math.max(...values);
          const pad = Math.max(1, (max - min) * 0.15);
          label = `${(max + pad - (max - min + pad * 2) * i / 4).toFixed(1)}°`;
        }
        ctx.fillStyle = '#94a3b8'; ctx.fillText(label, 2, y + 3);
      }
      ctx.strokeStyle = '#64748b';
      ctx.beginPath(); ctx.moveTo(left, top); ctx.lineTo(left, bottom); ctx.lineTo(right, bottom); ctx.stroke();

      entries.forEach(([, series]) => {
        const points = series.points;
        const allTimes = entries.flatMap(([, item]) => item.points.map(point => point.time));
        const first = Math.min(...allTimes), last = Math.max(...allTimes);
        const timeRange = Math.max(1, last - first);
        const allValues = entries.flatMap(([, item]) => item.points.map(point => point[key]));
        let min = key === 'humidity' ? 0 : Math.min(...allValues);
        let max = key === 'humidity' ? 100 : Math.max(...allValues);
        if (key !== 'humidity') { const pad = Math.max(1, (max - min) * 0.15); min -= pad; max += pad; }
        const range = Math.max(1, max - min);
        ctx.strokeStyle = series.color; ctx.fillStyle = series.color; ctx.lineWidth = 2;
        ctx.beginPath();
        points.forEach((point, index) => {
          const x = left + (right - left) * (point.time - first) / timeRange;
          const y = bottom - (bottom - top) * (point[key] - min) / range;
          if (index === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
        });
        ctx.stroke();
        const lastPoint = points[points.length - 1];
        const x = left + (right - left) * (lastPoint.time - first) / timeRange;
        const y = bottom - (bottom - top) * (lastPoint[key] - min) / range;
        ctx.beginPath(); ctx.arc(x, y, 3, 0, Math.PI * 2); ctx.fill();
      });

      document.getElementById(legendId).innerHTML = entries.map(([, series]) =>
        `<span class="legend-item"><i class="legend-dot" style="background:${series.color}"></i>${series.label}</span>`).join('');
    }

    function renderDhtCharts(data) {
      const state = collectDhtSamples(data);
      const section = document.getElementById('dht-charts');
      section.hidden = state.activeCount === 0;
      if (!state.activeCount) return;
      const hasSamples = [...chartHistory.entries()].some(([key, series]) => state.active.has(key) && series.points.length);
      document.getElementById('chart-hint').innerText = hasSamples ?
        'Hiển thị tối đa 60 mẫu gần nhất cho mỗi cảm biến đang cắm.' : 'Đã nhận DHT11, đang chờ mẫu hợp lệ...';
      drawChart('temperature-chart', 'temperature-legend', 'temperature', state.active);
      drawChart('humidity-chart', 'humidity-legend', 'humidity', state.active);
    }

    window.addEventListener('resize', () => {
      const data = window.lastStatusData;
      if (data) renderDhtCharts(data);
    });

    const sending = new Set();
    const commandMessages = {waiting:'Đang chờ xác nhận…', confirmed:'Opto đã xác nhận',
      mismatch:'Board đã nhận lệnh · Opto chưa đổi', timeout:'Chưa nhận xác nhận'};

    let statusRequest = 0;

    async function toggleSwitch(node, port, newState, button) {
      const key = node + ':' + port;
      if (sending.has(key)) return;
      sending.add(key);
      button.disabled = true;
      button.textContent = commandMessages.waiting;
      try {
        const response = await fetch(`/cmd?node=${encodeURIComponent(node)}&port=${port}&state=${newState}`);
        if (!response.ok && response.status !== 409) throw new Error('Command rejected');
        for (let attempt = 0; attempt < 5; attempt++) {
          if (attempt) await new Promise(resolve => setTimeout(resolve, 125));
          await fetchStatus();
          const data = window.lastStatusData;
          const ports = node === 'MASTER' ? data?.master_ports :
            data?.nodes?.find(item => item.name === node)?.ports;
          const state = ports?.find(item => item.port === port)?.opto;
          if (state === newState) break;
        }
      } catch (e) {
        button.textContent = 'Không gửi được lệnh';
        button.disabled = false;
      } finally {
        sending.delete(key);
      }
    }

    async function fullSyncNow() {
      secLeft = 30;
      document.getElementById('countdown').innerText = `Làm mới sau: 30s`;
      const dash = document.getElementById('dashboard');
      dash.innerHTML = `<div class="empty-msg">Đang quét lại danh sách thiết bị...</div>`;
      await fetchStatus(true);
    }

    function renderPortCard(nodeName, p) {
      const portName = portLabel(p.port);
      if (p.mod === 'LIGHT' || p.mod === 'FAN') {
        const isLight = p.mod === 'LIGHT';
        const loadOn = p.opto === 1;
        const nextCommand = loadOn ? 0 : 1;
        const pending = p.web_command === 'waiting' || sending.has(nodeName + ':' + p.port);
        const optoText = loadOn ? '⚡ Có điện tải' : '🔌 Ngắt tải';
        const cardClass = isLight ? 'light' : 'fan';
        const title = isLight ? `💡 Cổng ${portName} — Công tắc đèn` : `🌀 Cổng ${portName} — Công tắc quạt`;

        return `<div class="mod-card ${cardClass}">
          <div class="mod-info">
            <h4>${title}</h4>
            <p>Tải thực tế (Opto): <b>${optoText}</b></p>
            <p role="status">${pending ? commandMessages.waiting : (commandMessages[p.web_command] || '')}</p>
          </div>
          <button class="btn ${loadOn ? 'btn-on' : 'btn-off'}"
                  ${pending ? 'disabled' : ''} onclick="toggleSwitch('${nodeName}', ${p.port}, ${nextCommand}, this)">
            ${pending ? commandMessages.waiting : (loadOn ? 'ĐANG BẬT' : 'ĐANG TẮT')}
          </button>
        </div>`;
      }
      else if (p.mod === 'DHT11') {
        const valText = p.err ? `<i>${p.err}</i>` : p.sample === true ? `<span class="val-big">${p.temp}°C</span> &nbsp;|&nbsp; <span class="val-big" style="color:#38bdf8">${p.humi}%</span>` : `<i>Đang chờ mẫu hợp lệ...</i>`;
        return `<div class="mod-card dht">
          <div class="mod-info">
          <h4>🌡️ Cổng ${portName} — Cảm biến DHT11</h4>
            <p>Nhiệt độ & Độ ẩm môi trường</p>
          </div>
          <div>${valText}</div>
        </div>`;
      }
      if (p.mod === 'NONE') return `<div class="mod-card empty"><div class="mod-info"><h4>▫️ Cổng ${portName} — Trống</h4><p>Chưa cắm module</p></div></div>`;
      return `<div class="mod-card empty"><div class="mod-info"><h4>⚠️ Cổng ${portName} — Module không hợp lệ</h4><p>Kiểm tra lại module và kết nối</p></div></div>`;
    }

    function renderDiagnostics(data) {
      if (!data.diagnostics) return;
      const { uptime_s, boards, events, master } = data.diagnostics;
      const boardNames = ['S3', 'Trong nhà', 'Ngoài trời'];
      const duration = seconds => seconds < 60 ? `${seconds}s` : `${Math.floor(seconds / 60)}p ${seconds % 60}s`;
      const labels = { online: 'Có tín hiệu', offline: 'Mất kết nối', request: 'Gửi yêu cầu',
        accepted: 'S3 nhận lệnh', confirmed: 'Opto xác nhận', mismatch: 'Opto chưa khớp', timeout: 'Hết thời gian chờ' };
      const list = (id, values) => document.getElementById(id).replaceChildren(...values.map(value => {
        const item = document.createElement('li');
        item.textContent = value;
        return item;
      }));
      list('diagnostic-boards', boards.map(board => {
        const name = boardNames[board.id];
        if (board.age_s == null) return `${name} · Chưa có dữ liệu`;
        const status = board.online ? duration(board.connected_sec) : 'Mất kết nối';
        const loss = board.loss_pct == null ? 'Chưa đo' : `${board.lost_packets} (${board.loss_pct}%)`;
        return `${name} · ${status} · Nhận ${board.rx_packets} · Mất gói ${loss}`;
      }));
      list('diagnostic-board-details', boards.filter(board => board.age_s != null).map(board =>
        `${boardNames[board.id]} · Lần cuối ${board.age_s}s trước · Mất kết nối ${board.disconnect_count} lần · Khởi động lại ${board.restart_count} lần`));
      document.getElementById('diagnostic-status').textContent =
        `S3 hoạt động ${duration(uptime_s)} · ESP-NOW kênh ${data.espnow_channel}`;
      if (master) {
        const link = item => `${item.online ? duration(item.connected_sec) : 'Mất kết nối'} · ${item.disconnect_count} lần mất kết nối`;
        const commands = master.espnow_commands;
        const completed = commands.acknowledged + commands.timeout + commands.failed;
        const ack = completed ? `${commands.acknowledged}/${completed} (${commands.ack_pct}%)` : 'Chưa đo';
        document.getElementById('diagnostic-master').textContent =
          `Lệnh · ACK ${ack} · Hết hạn ${commands.timeout} · Lỗi khác ${commands.failed}`;
        document.getElementById('diagnostic-links').textContent =
          `Wi-Fi: ${link(master.links.wifi)} · MQTT: ${link(master.links.mqtt)} · Lệnh gửi: ${commands.requested}`;
      }
      list('diagnostic-events', events.length ? events.map(event =>
        `+${event.at_s}s · ${boardNames[event.board]}` +
        (event.port ? ` J${event.port + 2}` : '') +
        (event.request ? ` · w${event.request}` : '') + ` · ${labels[event.event] || event.event}`)
        : ['Chưa ghi nhận sự kiện trong phiên S3 này.']);
    }

    async function fetchStatus(isFullSync = false) {
      const request = ++statusRequest;
      try {
        const url = isFullSync ? '/api/status?sync=1' : '/api/status';
        const res = await fetch(url, {cache: 'no-store'});
        if (!res.ok) throw new Error('Status unavailable');
        const data = await res.json();
        if (request !== statusRequest) return;
        window.lastStatusData = data;
        renderDiagnostics(data);

        document.getElementById('net-status').innerText = `Chế độ: ${data.mode} | IP: ${data.ip}`;
        document.getElementById('node-count').innerText = `Board con đang kết nối: ${data.total_nodes}`;

        const dash = document.getElementById('dashboard');
        let html = '';

        const master = boardIdentity('', true);
        {
          html += `<div class="node-box master">
            <div class="node-title">
              <span>${master.icon} ${master.label}</span>
              <span class="badge-master">Board trung tâm</span>
            </div>`;
          (data.master_ports || []).forEach(p => { html += renderPortCard('MASTER', p); });
          html += `</div>`;
        }

        if ((data.nodes || []).length === 0) {
          html += `<div class="empty-msg">Chưa có board con nào kết nối qua ESP-NOW.</div>`;
        } else {
          data.nodes.forEach(node => {
            const identity = boardIdentity(node.name);
            const stats = data.diagnostics?.boards.find(board => board.id === identity.diagnosticId);

            html += `<div class="node-box">
              <div class="node-title">
                <span>${identity.icon} ${identity.label}</span>
                <span class="badge-online">Online (${node.ago}s trước)</span>
              </div>
              ${data.ap_active ? renderNodeStats(stats) : ''}`;
            (node.ports || []).forEach(p => { html += renderPortCard(node.name, p); });

            html += `</div>`;
          });
        }

        dash.innerHTML = html;
        renderDhtCharts(data);
      } catch (e) {
        if (request !== statusRequest) return;
        document.getElementById('net-status').innerText = 'Mất kết nối tới ESP32-S3...';
      }
    }

    fetchStatus();
    setInterval(() => { if (!sending.size) fetchStatus(false); }, 750);

    setInterval(() => {
      secLeft--;
      if (secLeft <= 0) {
        fullSyncNow();
      } else {
        document.getElementById('countdown').innerText = `Làm mới sau: ${secLeft}s`;
      }
    }, 1000);
  </script>
</body>
</html>
)rawliteral";

// ================= 8. NHẬN DỮ LIỆU ESP-NOW TỪ CÁC BOARD CON =================
static std::atomic<bool> outdoorUpdatePending{false};

struct WebCommand {
  std::atomic<uint32_t> expected{0};
  std::atomic<uint32_t> reply{0};
  uint32_t id = 0;
  uint32_t startedAt = 0;
  uint32_t lastSentAt = 0;
  uint8_t attempts = 0;
  bool recorded = false;
  int desired = 0;
};

WebCommand webCommands[3][2];
uint32_t webSequence = 0;

struct DiagnosticEvent {
  uint32_t at;
  uint32_t request;
  uint8_t board;
  uint8_t port;
  const char *event;
};

static DiagnosticEvent diagnosticEvents[24];
static size_t diagnosticCount = 0;
static size_t diagnosticNext = 0;
struct EspNowDiagnostics {
  bool hasHeartbeat = false;
  uint32_t heartbeat = 0;
  uint32_t heartbeatPeriod = 2000;
  uint32_t lastSeen = 0;
  uint32_t connectedSince = 0;
  uint32_t received = 0;
  uint32_t sequenced = 0;
  uint32_t lost = 0;
  uint32_t disconnects = 0;
  uint32_t restarts = 0;
  uint32_t sequence = 0;
  uint32_t bootId = 0;
  bool online = false;
  bool hasSequence = false;
  bool hasBootId = false;

  void expire(uint32_t now) {
    if (online && now - lastSeen > kEspNowOfflineAfterMs) {
      online = false;
      ++disconnects;
    }
  }
};

static EspNowDiagnostics espNowDiagnostics[3];
static portMUX_TYPE espNowDiagnosticLock = portMUX_INITIALIZER_UNLOCKED;
static bool diagnosticOnline[3] = {true, false, false};

struct LinkMetrics {
  bool initialized = false;
  bool online = false;
  uint32_t connectedSince = 0;
  uint32_t disconnects = 0;
};

struct CommandMetrics {
  uint32_t requested = 0;
  uint32_t acknowledged = 0;
  uint32_t timedOut = 0;
  uint32_t failed = 0;
};

static LinkMetrics wifiLinkMetrics;
static LinkMetrics mqttLinkMetrics;
static CommandMetrics espNowCommandMetrics;

// Allow a fresh Opto update after the command reply, within the gateway's 3 s deadline.
static constexpr uint32_t kOutdoorCommandTimeoutMs = 2400;
struct OutdoorCommand {
  char requestId[65] = {};
  uint32_t startedAt = 0;
  bool desired = false;
  bool replied = false;
  bool opto = false;
};
static OutdoorCommand outdoorCommands[2];
static portMUX_TYPE outdoorCommandLock = portMUX_INITIALIZER_UNLOCKED;

void recordOutdoorReply(uint8_t port, const char *request, int opto) {
  if (opto != 0 && opto != 1) return;
  portENTER_CRITICAL(&outdoorCommandLock);
  auto &pending = outdoorCommands[port];
  if (pending.requestId[0] && (strcmp(request, pending.requestId) == 0 ||
      (!request[0] && pending.replied && opto == int(pending.desired)))) {
    // Once confirmed, a later packet cannot undo the result.
    if (!pending.replied || pending.opto != pending.desired) pending.opto = opto == 1;
    pending.replied = true;
  }
  portEXIT_CRITICAL(&outdoorCommandLock);
}

void finishOutdoorCommands(uint32_t now) {
  for (uint8_t port = 0; port < 2; ++port) {
    OutdoorCommand result;
    portENTER_CRITICAL(&outdoorCommandLock);
    auto &pending = outdoorCommands[port];
    if (pending.requestId[0] && ((pending.replied && pending.opto == pending.desired) ||
        now - pending.startedAt >= kOutdoorCommandTimeoutMs)) {
      result = pending;
      pending = {};
    }
    portEXIT_CRITICAL(&outdoorCommandLock);
    if (!result.requestId[0]) continue;
    const bool confirmed = result.replied && result.opto == result.desired;
    mqttRuntime.publishAck(2 + port, result.requestId, confirmed, result.opto,
        confirmed ? nullptr : result.replied ? "feedback_mismatch" : "espnow_timeout");
    if (confirmed) ++espNowCommandMetrics.acknowledged;
    else if (result.replied) ++espNowCommandMetrics.failed;
    else ++espNowCommandMetrics.timedOut;
  }
}


void updateLinkMetrics(LinkMetrics &metrics, bool online, uint32_t now) {
  if (!metrics.initialized) {
    metrics.initialized = true;
    metrics.online = online;
    if (online) metrics.connectedSince = now;
    return;
  }
  if (metrics.online && !online) ++metrics.disconnects;
  if (!metrics.online && online) metrics.connectedSince = now;
  metrics.online = online;
}

void recordCommandOutcome(const char *status) {
  if (strcmp(status, "confirmed") == 0) ++espNowCommandMetrics.acknowledged;
  else if (strcmp(status, "timeout") == 0) ++espNowCommandMetrics.timedOut;
  else ++espNowCommandMetrics.failed;
}

void fillCentralDiagnostics(JsonObject target) {
  JsonObject links = target["links"].to<JsonObject>();
  JsonObject wifi = links["wifi"].to<JsonObject>();
  wifi["online"] = wifiLinkMetrics.online;
  wifi["connected_sec"] = wifiLinkMetrics.online
      ? (millis() - wifiLinkMetrics.connectedSince) / 1000 : 0;
  wifi["disconnect_count"] = wifiLinkMetrics.disconnects;
  JsonObject mqtt = links["mqtt"].to<JsonObject>();
  mqtt["online"] = mqttLinkMetrics.online;
  mqtt["connected_sec"] = mqttLinkMetrics.online
      ? (millis() - mqttLinkMetrics.connectedSince) / 1000 : 0;
  mqtt["disconnect_count"] = mqttLinkMetrics.disconnects;

  JsonObject commands = target["espnow_commands"].to<JsonObject>();
  commands["requested"] = espNowCommandMetrics.requested;
  commands["acknowledged"] = espNowCommandMetrics.acknowledged;
  commands["timeout"] = espNowCommandMetrics.timedOut;
  commands["failed"] = espNowCommandMetrics.failed;
  const uint32_t completed = espNowCommandMetrics.acknowledged +
      espNowCommandMetrics.timedOut + espNowCommandMetrics.failed;
  if (completed) {
    commands["ack_pct"] = round(espNowCommandMetrics.acknowledged * 1000.0 / completed) / 10.0;
    commands["timeout_pct"] = round(espNowCommandMetrics.timedOut * 1000.0 / completed) / 10.0;
  } else {
    commands["ack_pct"] = nullptr;
    commands["timeout_pct"] = nullptr;
  }
}

void recordEspNowPacket(uint8_t board, const JsonDocument &doc) {
  const bool hasSequence = doc["seq"].is<uint32_t>();
  const bool hasBootId = doc["boot"].is<uint32_t>();
  const uint32_t sequence = doc["seq"] | uint32_t(0);
  const uint32_t bootId = doc["boot"] | uint32_t(0);
  uint32_t missed = 0;
  bool restarted = false;
  portENTER_CRITICAL(&espNowDiagnosticLock);
  const uint32_t now = millis();
  auto &stats = espNowDiagnostics[board];
  stats.expire(now);
  if (!stats.online) stats.connectedSince = now;
  stats.online = true;
  stats.lastSeen = now;
  ++stats.received;
  const bool heartbeat5s = doc["h5"].is<uint32_t>();
  const JsonVariantConst heartbeat = heartbeat5s ? doc["h5"] : doc["heartbeat_seq"];
  if (hasBootId && heartbeat.is<uint32_t>() &&
      (!stats.hasHeartbeat || bootId != stats.bootId ||
       (sequence - stats.sequence > 0 && sequence - stats.sequence < 0x80000000U))) {
    stats.hasHeartbeat = true;
    stats.heartbeat = heartbeat.as<uint32_t>();
    stats.heartbeatPeriod = heartbeat5s ? kOnlineHeartbeatMs : 2000;
  } else if (hasBootId && bootId != stats.bootId) {
    stats.hasHeartbeat = false;
  }
  if (hasSequence) {
    const uint32_t distance = sequence - stats.sequence;
    restarted = stats.hasSequence && (hasBootId && stats.hasBootId
      ? bootId != stats.bootId : sequence < stats.sequence && distance >= 0x80000000U);
    if (!stats.hasSequence || restarted || (distance > 0 && distance < 0x80000000U)) {
      if (restarted) ++stats.restarts;
      if (stats.hasSequence && !restarted) missed = distance - 1;
      stats.lost += missed;
      ++stats.sequenced;
      stats.sequence = sequence;
      stats.hasSequence = true;
      stats.hasBootId = hasBootId;
      stats.bootId = bootId;
    }
  } else {
    stats.hasSequence = false;
  }
  portEXIT_CRITICAL(&espNowDiagnosticLock);
  if (missed) Serial.printf("ESP_NOW_LOSS board=%u missed=%lu\n", board, static_cast<unsigned long>(missed));
  if (restarted) Serial.printf("ESP_NOW_SEQUENCE_RESTART board=%u\n", board);
}

void recordDiagnostic(uint8_t board, uint8_t port, const char *event, uint32_t request = 0) {
  diagnosticEvents[diagnosticNext] = {millis(), request, board, port, event};
  diagnosticNext = (diagnosticNext + 1) % 24;
  if (diagnosticCount < 24) ++diagnosticCount;
}

int webBoard(const String &name) {
  if (name == "MASTER") return 0;
  if (name == "NODE_1") return 1;
  if (name == "NODE_2") return 2;
  return -1;
}

const char *webCommandStatus(WebCommand &command) {
  if (!command.id) return "";
  const uint32_t reply = command.reply.load();
  if (reply / 2 == command.id) {
    if (int(reply % 2) == command.desired) return "confirmed";
    if (millis() - command.startedAt < 500) return "waiting";
    command.expected.store(0);
    return "mismatch";
  }
  if (millis() - command.startedAt < 4000) return "waiting";
  command.expected.store(0);
  return "timeout";
}


void executeCommand(String targetNode, int portNum, int state, const char *requestId);

void retryPendingCommands() {
  constexpr uint32_t retryIntervalMs = 250;
  constexpr uint8_t maxAttempts = 12;
  const uint32_t now = millis();
  for (uint8_t board = 1; board < 3; ++board) {
    const char *target = board == 1 ? "NODE_1" : "NODE_2";
    for (uint8_t port = 0; port < 2; ++port) {
      auto &command = webCommands[board][port];
      if (!command.id || command.attempts >= maxAttempts ||
          now - command.lastSentAt < retryIntervalMs ||
          strcmp(webCommandStatus(command), "waiting") != 0) continue;
      char request[16];
      snprintf(request, sizeof(request), "w%lu", static_cast<unsigned long>(command.id));
      executeCommand(target, port + 1, command.desired, request);
      command.lastSentAt = now;
      ++command.attempts;
    }
  }
}

void updateDiagnostics() {
  for (uint8_t board = 1; board < 3; ++board) {
    portENTER_CRITICAL(&espNowDiagnosticLock);
    espNowDiagnostics[board].expire(millis());
    const bool online = espNowDiagnostics[board].online;
    portEXIT_CRITICAL(&espNowDiagnosticLock);
    if (online != diagnosticOnline[board]) {
      diagnosticOnline[board] = online;
      recordDiagnostic(board, 0, online ? "online" : "offline");
    }
    for (uint8_t port = 0; port < 2; ++port) {
      auto &command = webCommands[board][port];
      if (!command.id || command.recorded) continue;
      const char *status = webCommandStatus(command);
      if (strcmp(status, "waiting") == 0) continue;
      recordDiagnostic(board, port + 1, status, command.id);
      recordCommandOutcome(status);
      command.recorded = true;
    }
  }
}

uint32_t nextWebRequest() {
  if (++webSequence > 0x7fffffffU) webSequence = 1;
  return webSequence;
}

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
#else
void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
#endif
  JsonDocument doc;
  if (deserializeJson(doc, incomingData, len)) return;

  if (doc["type"] == "telemetry") {
    String nodeName = doc["name"].as<String>();
    int idx = getOrAddNode(nodeName);
    if (idx == -1) return;

    const int sourceBoard = webBoard(nodeName);
    if (sourceBoard > 0) recordEspNowPacket(sourceBoard, doc);
    nodes[idx].lastSeen = millis();
    nodes[idx].firmwareVersion = doc["fw_id"] == 110 ? "v1.1.0" : (doc["fw_id"] == 102 ? "v1.0.2" : "unknown");
    nodes[idx].otaDemoMode = "status-only";
    nodes[idx].otaDemoTransport = "espnow-via-s3";
    JsonArray ports = doc["ports"].as<JsonArray>();

    for (JsonObject p : ports) {
      int pIdx = p["port"].as<int>() - 1;
      if (pIdx < 0 || pIdx > 1) continue;

      String mod = p["mod"].as<String>();
      nodes[idx].ports[pIdx].mod = mod;
      if (mod != "DHT11") nodes[idx].ports[pIdx].hasDhtSample = false;
      const char *request = p["request_id"] | "";
      const int board = webBoard(nodeName);
      if (board == 2 && (mod == "LIGHT" || mod == "FAN")) {
        recordOutdoorReply(pIdx, request, p["opto"] | -1);
      }
      if (board > 0 && request[0] == 'w' && (mod == "LIGHT" || mod == "FAN")) {
        auto &command = webCommands[board][pIdx];
        const uint32_t id = command.expected.load();
        char expected[16];
        snprintf(expected, sizeof(expected), "w%lu", static_cast<unsigned long>(id));
        if (id && strcmp(request, expected) == 0) {
          command.reply.store(id * 2 + ((p["opto"] | 0) == 1));
        }
      } else if (!request[0] && board > 0 && (mod == "LIGHT" || mod == "FAN")) {
        auto &command = webCommands[board][pIdx];
        const uint32_t id = command.expected.load();
        uint32_t reply = command.reply.load();
        if (id && reply / 2 == id && (p["opto"] | -1) != int(reply % 2) &&
            (p["opto"] | -1) == command.desired) {
          command.reply.compare_exchange_strong(reply, id * 2 + ((p["opto"] | 0) == 1));
        }
      }

      if (mod == "LIGHT" || mod == "FAN") {
        nodes[idx].ports[pIdx].cmd = p["cmd"] | 0;
        nodes[idx].ports[pIdx].opto = p["opto"] | 0;
      } else if (mod == "DHT11") {
        if (p["err"].is<const char*>()) {
          nodes[idx].ports[pIdx].err = p["err"].as<String>();
          nodes[idx].ports[pIdx].hasDhtSample = false;
        } else {
          nodes[idx].ports[pIdx].err = "";
          nodes[idx].ports[pIdx].temp = p["temp"] | 0.0f;
          nodes[idx].ports[pIdx].humi = p["humi"] | 0.0f;
          nodes[idx].ports[pIdx].hasDhtSample = true;
        }
      }
    }
    if (nodeName == "NODE_2") outdoorUpdatePending.store(true);
  }
}

// ================= 9. GỬI LỆNH ĐIỀU KHIỂN =================
void executeCommand(String targetNode, int portNum, int state, const char *requestId = nullptr) {
  if (portNum != 1 && portNum != 2) return;
  if (state != 0 && state != 1) return;

  if (targetNode.equalsIgnoreCase("MASTER")) {
    int idx = portNum - 1;
    if (localPorts[idx].currentType == MOD_SWITCH_LIGHT || localPorts[idx].currentType == MOD_SWITCH_FAN) {
      switch_target::apply(localPorts[idx], state == 1);
      Serial.printf(">> [MASTER] %s Cong %d\n", state ? "BAT" : "TAT", portNum);
    }
    return;
  }

  JsonDocument doc;
  doc["type"] = "cmd";
  doc["target"] = targetNode;
  doc["port"] = portNum;
  doc["state"] = state;
  if (requestId && requestId[0]) doc["request_id"] = requestId;

  char buffer[160];
  if (measureJson(doc) >= sizeof(buffer)) return;
  size_t len = serializeJson(doc, buffer);
  esp_now_send(broadcastAddress, (uint8_t *)buffer, len);
  Serial.printf(">> Gui lenh xuong %s: %s Cong %d\n", targetNode.c_str(), state ? "BAT" : "TAT", portNum);
}

const char *mqttModuleKind(const String &mod) {
  if (mod == "LIGHT") return "light_switch";
  if (mod == "FAN") return "fan_switch";
  if (mod == "DHT11") return "dht11";
  return mod == "NONE" ? "empty" : "invalid";
}

// The ESP-NOW expiry also covers the 10-second offline cadence.

bool outdoorIsOnline(int index) {
  return index >= 0 && millis() - nodes[index].lastSeen <= kEspNowOfflineAfterMs;
}

struct LocalMqttFeedback {
  char id[65] = {};
  uint32_t startedAt = 0;
  uint32_t matchedAt = 0;
  int module = 0;
  bool target = false;
  bool matching = false;
};
static LocalMqttFeedback localFeedback[2];

void finishLocalMqttCommand(uint8_t slot, bool opto, uint32_t now) {
  auto &pending = localFeedback[slot];
  if (!pending.id[0]) return;
  const char *error = nullptr;
  bool confirmed = false;
  if (localPorts[slot].currentType != pending.module) error = "module_changed";
  else if (now - pending.startedAt >= 500) error = "feedback_mismatch";
  else if (opto != pending.target) pending.matching = false;
  else if (!pending.matching) {
    pending.matching = true;
    pending.matchedAt = now;
  } else confirmed = now - pending.matchedAt >= 30;
  if (!confirmed && !error) return;
  mqttRuntime.publishAck(slot, pending.id, confirmed, opto, error);
  pending = {};
}

void handleMqttCommand(uint8_t slotIndex, const char *requestId, bool value) {
  if (slotIndex < 2) {
    LocalPortConfig &port = localPorts[slotIndex];
    if (port.currentType != MOD_SWITCH_LIGHT && port.currentType != MOD_SWITCH_FAN) {
      mqttRuntime.publishAck(slotIndex, requestId, false, false, "module_not_switch");
      return;
    }
    auto &pending = localFeedback[slotIndex];
    if (pending.id[0]) {
      if (strcmp(pending.id, requestId) != 0)
        mqttRuntime.publishAck(slotIndex, requestId, false, false, "command_pending");
      return;
    }
    if (!requestId[0] || strlen(requestId) > 64) return;
    strlcpy(pending.id, requestId, sizeof(pending.id));
    pending.startedAt = millis();
    pending.module = port.currentType;
    pending.target = value;
    switch_target::apply(port, value);
    return;
  }

  const uint8_t remotePort = slotIndex - 2;
  const int nodeIndex = getOrAddNode("NODE_2");
  if (!outdoorIsOnline(nodeIndex)) {
    mqttRuntime.publishAck(slotIndex, requestId, false, false, "board_offline");
    return;
  }
  if (remotePort >= 2 || !requestId[0] || strlen(requestId) > 64) return;
  portENTER_CRITICAL(&outdoorCommandLock);
  auto &pending = outdoorCommands[remotePort];
  const bool busy = pending.requestId[0];
  if (!busy) {
    strlcpy(pending.requestId, requestId, sizeof(pending.requestId));
    pending.startedAt = millis();
    pending.desired = value;
  }
  portEXIT_CRITICAL(&outdoorCommandLock);
  if (busy) {
    mqttRuntime.publishAck(slotIndex, requestId, false, false, "command_pending");
    return;
  }
  ++espNowCommandMetrics.requested;
  executeCommand("NODE_2", remotePort + 1, value ? 1 : 0, requestId);
}

void fillDiagnosticsSnapshot(JsonDocument &doc) {
  doc["schema_version"] = 1;
  doc["board_id"] = "INDOOR_S3";
  doc["uptime_s"] = millis() / 1000;

  JsonArray boards = doc["boards"].to<JsonArray>();
  static const char *boardIds[] = {"INDOOR_ESP32", "OUTDOOR_ESP32"};
  for (uint8_t index = 1; index < 3; ++index) {
    EspNowDiagnostics stats;
    portENTER_CRITICAL(&espNowDiagnosticLock);
    stats = espNowDiagnostics[index];
    portEXIT_CRITICAL(&espNowDiagnosticLock);

    JsonObject item = boards.add<JsonObject>();
    item["board_id"] = boardIds[index - 1];
    item["online"] = stats.online;
    item["age_s"] = stats.received ? (millis() - stats.lastSeen) / 1000 : 0;
    item["connected_sec"] = stats.online ? (millis() - stats.connectedSince) / 1000 : 0;
    item["disconnect_count"] = stats.disconnects;
    if (stats.hasHeartbeat) {
      item["heartbeat_boot"] = stats.bootId;
      item["heartbeat_seq"] = stats.heartbeat;
      item["heartbeat_period_ms"] = stats.heartbeatPeriod;
    }
    item["rx_packets"] = stats.received;
    item["lost_packets"] = stats.lost;
    item["restart_count"] = stats.restarts;
    if (stats.sequenced) {
      const double expected = static_cast<double>(stats.sequenced) + stats.lost;
      item["loss_pct"] = round(stats.lost * 1000.0 / expected) / 10.0;
    } else {
      item["loss_pct"] = nullptr;
    }
  }

  fillCentralDiagnostics(doc.as<JsonObject>());
}

void publishLocalMqttSnapshot(bool sync) {
  if (!mqttRuntime.connected()) return;
  static const String statusBootId(esp_random(), HEX);
  static uint32_t statusSequence = 0;
  ++statusSequence;
  static DhtPublishClock dhtClock[2];
  JsonDocument diagnostics;
  fillDiagnosticsSnapshot(diagnostics);
  for (uint8_t i = 0; i < 2; ++i) {
    const auto &p = localPorts[i];
    const bool isSwitch = p.currentType == MOD_SWITCH_LIGHT || p.currentType == MOD_SWITCH_FAN;
    const bool hasSample = p.currentType == MOD_DHT11 && p.hasDhtSample && p.lastErr.isEmpty();
    mqttRuntime.publishPort(i, true, mqttModuleKind(p.currentType == MOD_NONE ? "NONE" :
        p.currentType == MOD_SWITCH_LIGHT ? "LIGHT" : p.currentType == MOD_SWITCH_FAN ? "FAN" : "DHT11"),
        isSwitch, p.isOn, isSwitch && digitalRead(p.pinStatus) == LOW, hasSample,
        p.lastTemp, p.lastHumi, p.lastErr.c_str(), ++mqttTelemetrySeq,
        i == 0 ? &diagnostics : nullptr, i == 0 ? statusBootId.c_str() : nullptr, statusSequence, gatewayHeartbeat.sequence(),
        dhtClock[i].due(gatewayHeartbeat.sequence() * kOnlineHeartbeatMs, p.currentType == MOD_DHT11, hasSample, sync));
  }

}

void publishOutdoorMqttSnapshot(bool sync) {
  static DhtPublishClock dhtClock[2];
  const int nodeIndex = getOrAddNode("NODE_2");
  const bool childOnline = outdoorIsOnline(nodeIndex);
  if (nodeIndex < 0) return;
  const NodeData &outdoor = nodes[nodeIndex];
  JsonDocument diagnostics;
  fillDiagnosticsSnapshot(diagnostics);
  const JsonVariantConst heartbeat = diagnostics["boards"][1];
  const bool sequenced = heartbeat["heartbeat_period_ms"] == kOnlineHeartbeatMs;
  const uint32_t boot = heartbeat["heartbeat_boot"] | 0U;
  static bool lastSequenced = false;
  static uint32_t lastBoot = 0;
  sync |= sequenced != lastSequenced || (sequenced && boot != lastBoot);
  lastSequenced = sequenced;
  lastBoot = boot;
  const uint32_t sampleClock = sequenced
      ? heartbeat["heartbeat_seq"].as<uint32_t>() * kOnlineHeartbeatMs : millis();
  mqttRuntime.setSlotFirmwareInfo(2, outdoor.firmwareVersion.c_str(),
      outdoor.otaDemoMode.c_str(), outdoor.otaDemoTransport.c_str());
  mqttRuntime.setSlotFirmwareInfo(3, outdoor.firmwareVersion.c_str(),
      outdoor.otaDemoMode.c_str(), outdoor.otaDemoTransport.c_str());
  for (uint8_t i = 0; i < 2; ++i) {
    auto &p = nodes[nodeIndex].ports[i];
    const bool isSwitch = p.mod == "LIGHT" || p.mod == "FAN";
    const bool hasSample = p.mod == "DHT11" && p.hasDhtSample && p.err.isEmpty();
    const uint8_t slot = 2 + i;
    mqttRuntime.publishPort(slot, childOnline, mqttModuleKind(p.mod), isSwitch,
        p.cmd == 1, p.opto, hasSample, p.temp, p.humi, p.err.c_str(), ++mqttTelemetrySeq,
        i == 0 ? &diagnostics : nullptr, nullptr, 0, 0,
        dhtClock[i].due(sampleClock, childOnline && p.mod == "DHT11", hasSample, sync));

  }
}

// ================= 10. XỬ LÝ CÁC API WEB SERVER =================
void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleApiStatus() {
  if (server.hasArg("sync")) {
    cleanupOfflineNodes();
  }

  JsonDocument doc;
  bool isAP = localApActive;
  doc["mode"] = isAP ? "Phát Wi-Fi nội bộ (AP)" : "Đã nối Router Wi-Fi";
  doc["ip"] = isAP ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  doc["wifi_connected"] = WiFi.status() == WL_CONNECTED;
  doc["mqtt_connected"] = mqttRuntime.connected();
  doc["mqtt_state"] = mqttRuntime.connectionState();
  doc["gateway_ready"] = mqttRuntime.gatewayReady();
  doc["ap_active"] = localApActive;
  doc["espnow_channel"] = espNowChannel;

  JsonArray arrMaster = doc["master_ports"].to<JsonArray>();
  for (int p = 0; p < 2; p++) {
    JsonObject pObj = arrMaster.add<JsonObject>();
    pObj["port"] = p + 1;

    switch (localPorts[p].currentType) {
      case MOD_NONE:
        pObj["mod"] = "NONE";
        break;
      case MOD_SWITCH_LIGHT:
        pObj["mod"] = "LIGHT";
        pObj["cmd"] = localPorts[p].isOn ? 1 : 0;
        pObj["opto"] = (digitalRead(localPorts[p].pinStatus) == LOW) ? 1 : 0;
        break;
      case MOD_SWITCH_FAN:
        pObj["mod"] = "FAN";
        pObj["cmd"] = localPorts[p].isOn ? 1 : 0;
        pObj["opto"] = (digitalRead(localPorts[p].pinStatus) == LOW) ? 1 : 0;
        break;
      case MOD_DHT11:
        pObj["mod"] = "DHT11";
        pObj["temp"] = localPorts[p].lastTemp;
        pObj["humi"] = localPorts[p].lastHumi;
        pObj["err"] = localPorts[p].lastErr;
        pObj["sample"] = localPorts[p].hasDhtSample;
        break;
    }
  }

  JsonArray arrNodes = doc["nodes"].to<JsonArray>();
  unsigned long now = millis();
  int activeCount = 0;

  for (int i = 0; i < nodeCount; i++) {
    unsigned long diff = now - nodes[i].lastSeen;
    if (diff > kEspNowOfflineAfterMs) continue;

    activeCount++;
    JsonObject nObj = arrNodes.add<JsonObject>();
    nObj["name"] = nodes[i].name;
    nObj["ago"] = diff / 1000;
    JsonArray arrPorts = nObj["ports"].to<JsonArray>();

    for (int p = 0; p < 2; p++) {
      JsonObject pObj = arrPorts.add<JsonObject>();
      const int board = webBoard(nodes[i].name);
      if (board > 0) pObj["web_command"] = webCommandStatus(webCommands[board][p]);
      pObj["port"] = p + 1;
      pObj["mod"] = nodes[i].ports[p].mod;
      pObj["cmd"] = nodes[i].ports[p].cmd;
      pObj["opto"] = nodes[i].ports[p].opto;
      pObj["temp"] = nodes[i].ports[p].temp;
      pObj["humi"] = nodes[i].ports[p].humi;
      pObj["err"] = nodes[i].ports[p].err;
      pObj["sample"] = nodes[i].ports[p].hasDhtSample;
    }
  }

  doc["total_nodes"] = activeCount;
  JsonObject diagnostics = doc["diagnostics"].to<JsonObject>();
  diagnostics["uptime_s"] = millis() / 1000;
  JsonArray diagBoards = diagnostics["boards"].to<JsonArray>();
  for (uint8_t board = 0; board < 3; ++board) {
    JsonObject item = diagBoards.add<JsonObject>();
    item["id"] = board;
    item["online"] = true;
    if (board == 0) continue;
    portENTER_CRITICAL(&espNowDiagnosticLock);
    const auto stats = espNowDiagnostics[board];
    const uint32_t sampleTime = millis();
    portEXIT_CRITICAL(&espNowDiagnosticLock);
    item["online"] = stats.online;
    if (!stats.received) continue;
    item["age_s"] = (sampleTime - stats.lastSeen) / 1000;
    item["connected_sec"] = stats.online ? (sampleTime - stats.connectedSince) / 1000 : 0;
    item["disconnect_count"] = stats.disconnects;
    item["rx_packets"] = stats.received;
    item["restart_count"] = stats.restarts;
    if (stats.sequenced) {
      item["lost_packets"] = stats.lost;
      const double expected = static_cast<double>(stats.sequenced) + stats.lost;
      item["loss_pct"] = round(stats.lost * 1000.0 / expected) / 10.0;
    }
  }
  fillCentralDiagnostics(diagnostics["master"].to<JsonObject>());
  JsonArray events = diagnostics["events"].to<JsonArray>();
  for (size_t i = 0; i < diagnosticCount; ++i) {
    const auto &entry = diagnosticEvents[(diagnosticNext + 23 - i) % 24];
    JsonObject event = events.add<JsonObject>();
    event["at_s"] = entry.at / 1000;
    event["board"] = entry.board;
    event["port"] = entry.port;
    event["request"] = entry.request;
    event["event"] = entry.event;
  }

  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

void handleWebCmd() {
  const String node = server.arg("node");
  const String portArg = server.arg("port");
  const String stateArg = server.arg("state");
  const int board = webBoard(node);
  if (board < 0 || (portArg != "1" && portArg != "2") ||
      (stateArg != "0" && stateArg != "1")) {
    server.send(400, "text/plain", "Bad Request");
    return;
  }
  const int port = portArg.toInt() - 1;
  const int state = stateArg.toInt();
  if (board == 0) {
    if (localPorts[port].currentType != MOD_SWITCH_LIGHT &&
        localPorts[port].currentType != MOD_SWITCH_FAN) {
      server.send(422, "text/plain", "Module is not a switch");
      return;
    }
    const uint32_t request = nextWebRequest();
    recordDiagnostic(board, port + 1, "request", request);
    executeCommand(node, port + 1, state);
    recordDiagnostic(board, port + 1, "accepted", request);
    server.send(200, "text/plain", "OK");
    return;
  }

  auto &command = webCommands[board][port];
  if (strcmp(webCommandStatus(command), "waiting") == 0) {
    server.send(409, "text/plain", "Command pending");
    return;
  }
  bool available = false;
  for (int i = 0; i < nodeCount; ++i) {
    if (nodes[i].name != node || !outdoorIsOnline(i)) continue;
    const String &mod = nodes[i].ports[port].mod;
    available = mod == "LIGHT" || mod == "FAN";
    break;
  }
  if (!available) {
    server.send(422, "text/plain", "Switch unavailable");
    return;
  }

  command.id = nextWebRequest();
  command.recorded = false;
  ++espNowCommandMetrics.requested;
  recordDiagnostic(board, port + 1, "request", command.id);
  command.desired = state;
  command.startedAt = millis();
  command.lastSentAt = command.startedAt;
  command.attempts = 1;
  command.reply.store(0);
  command.expected.store(command.id);
  char request[16];
  snprintf(request, sizeof(request), "w%lu", static_cast<unsigned long>(command.id));
  executeCommand(node, port + 1, state, request);
  server.send(202, "text/plain", "Command pending");
}

bool startLocalAp() {
  static unsigned long lastAttemptAt = 0;
  if (localApActive) return true;
  if (lastAttemptAt != 0 && millis() - lastAttemptAt < 3000) return false;
  lastAttemptAt = millis();

  const IPAddress apIp(192, 168, 4, 1);
  const IPAddress subnet(255, 255, 255, 0);
  WiFi.mode(WIFI_AP_STA);
  if (espNowChannel < 1 || espNowChannel > 13) espNowChannel = ESPNOW_CHANNEL;
  if (!WiFi.softAPConfig(apIp, apIp, subnet)) {
    Serial.println("AP_CONFIG_FAILED");
    return false;
  }
  if (!WiFi.softAP(AP_WIFI_SSID, AP_WIFI_PASS, espNowChannel)) {
    Serial.println("AP_START_FAILED");
    return false;
  }

  localApActive = true;
  Serial.printf("AP_READY ssid=%s ip=%s channel=%u\n", AP_WIFI_SSID,
                WiFi.softAPIP().toString().c_str(),
                static_cast<unsigned int>(espNowChannel));
  return true;
}

// ================= 11. QUÉT WI-FI & CHUYỂN ĐỔI CHẾ ĐỘ AP TỰ ĐỘNG =================
void setupWiFiAndMode() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  if (oledReady) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SH110X_WHITE);
    display.setCursor(0, 24);
    display.println("Dang quet mang WiFi...");
    display.display();
  }

  homeNetworkConfigured = network_config::load(homeNetwork);
  wifiProfiles.begin(homeNetworkConfigured ? &homeNetwork : nullptr);
  bool connected = false;
  if (homeNetworkConfigured) {
    Serial.println("Dang ket noi Wi-Fi da provision...");
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
      delay(500);
      retry++;
    }
    if (WiFi.status() == WL_CONNECTED) {
      connected = true;
      espNowChannel = WiFi.channel();
      Serial.printf("\n>> Ket noi Wi-Fi thanh cong! IP: %s (Kenh %d)\n",
                    WiFi.localIP().toString().c_str(), WiFi.channel());
    }
  }
  if (!homeNetworkConfigured) {
    Serial.println("Wi-Fi chinh chua co; dang thu profile hotspot da luu neu co...");
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
      delay(500);
      retry++;
    }
    if (WiFi.status() == WL_CONNECTED) {
      connected = true;
      espNowChannel = WiFi.channel();
      Serial.printf("\n>> Ket noi hotspot thanh cong! IP: %s (Kenh %d)\n",
                    WiFi.localIP().toString().c_str(), WiFi.channel());
    }
  }

  if (!connected) {
    Serial.println("\n>> Khong ket noi duoc Wi-Fi ngoai -> Phat Wi-Fi noi bo (AP)!");
    WiFi.disconnect();
    startLocalAp();
  }
}

void maintainWifiAndMode() {
  static bool previousGatewayReady = false;
  if (const char *host = wifiProfiles.tick()) {
    mqttRuntime.setHost(host);
  }
  if (WiFi.status() == WL_CONNECTED) espNowChannel = WiFi.channel();
  mqttRuntime.loop();

  const bool gatewayReady = mqttRuntime.gatewayReady();
  if (gatewayReady != previousGatewayReady) {
    previousGatewayReady = gatewayReady;
    Serial.printf("MODE %s\n", gatewayReady ? "ONLINE" : "BACKUP");
  }
  if (!gatewayReady && !localApActive) {
    startLocalAp();
  } else if (gatewayReady && localApActive && WiFi.mode(WIFI_STA)) {
    localApActive = false;
  }
}

void handleSerialCommand() {
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim();
    input.toUpperCase();
    if (wifiProfiles.handleSerialCommand(input)) return;

    char targetNode[20], actionStr[10];
    int portNum = 0;

    if (sscanf(input.c_str(), "%19s %d %9s", targetNode, &portNum, actionStr) == 3) {
      int state = -1;
      String act = String(actionStr);
      if (act == "ON" || act == "1") state = 1;
      else if (act == "OFF" || act == "0") state = 0;

      if ((portNum == 1 || portNum == 2) && (state == 0 || state == 1)) {
        executeCommand(String(targetNode), portNum, state);
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(70);
  delay(1000);
  analogReadResolution(12);

  // 1. Khởi tạo OLED SH1106 (tự dò địa chỉ 0x3C hoặc 0x3D)
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);
  if (display.begin(0x3C, true) || display.begin(0x3D, true)) {
    oledReady = true;
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SH110X_WHITE);
    display.setCursor(12, 26);
    display.println("Khoi dong SH1106...");
    display.display();
    Serial.println(">> Khoi tao OLED SH1106 thanh cong!");
  } else {
    Serial.println(">> Canh bao: Khong tim thay OLED SH1106 (kiem tra day SDA=8, SCL=9)!");
  }

  // 2. Quét Wi-Fi hoặc phát AP dự phòng
  setupWiFiAndMode();

  // 3. Khởi tạo ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Loi khoi tao ESP-NOW!");
    return;
  }
  esp_now_register_recv_cb(onDataRecv);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  mqttRuntime.begin("INDOOR_S3", "INDOOR_S3_J3", "INDOOR_S3_J4", handleMqttCommand);
  mqttRuntime.setSlotFirmwareInfo(0, kFirmwareVersion, kOtaDemoMode, kOtaDemoTransport);
  mqttRuntime.setSlotFirmwareInfo(1, kFirmwareVersion, kOtaDemoMode, kOtaDemoTransport);
  mqttRuntime.addSlot("OUTDOOR_ESP32_J3", "OUTDOOR_ESP32", "J3",
      "v1.0.2", kOtaDemoMode, "espnow-via-s3");
  mqttRuntime.addSlot("OUTDOOR_ESP32_J4", "OUTDOOR_ESP32", "J4",
      "v1.0.2", kOtaDemoMode, "espnow-via-s3");

  // 4. Khởi động Web Server
  server.on("/", handleRoot);
  server.on("/api/status", handleApiStatus);
  server.on("/cmd", handleWebCmd);
  server.begin();

  updateOLED();
  Serial.println("=== BOARD CHU ESP32-S3 + SH1106 SAN SANG ===");
}

void publishParentWifiStatus() {
  static uint32_t lastSent = 0;
  static bool sent = false;
  static bool lastOnline = false;
  const uint32_t now = millis();
  const bool online = WiFi.status() == WL_CONNECTED;
  if (sent && online == lastOnline && now - lastSent < kParentStatusIntervalMs) return;
  const char *payload = online ? R"({"type":"parent_wifi","online":true})"
                               : R"({"type":"parent_wifi","online":false})";
  esp_now_send(broadcastAddress, reinterpret_cast<const uint8_t *>(payload), strlen(payload));
  sent = true;
  lastOnline = online;
  lastSent = now;
}

void loop() {
  scanAndReadLocalPorts();
  maintainWifiAndMode();
  updateLinkMetrics(wifiLinkMetrics, WiFi.status() == WL_CONNECTED, millis());
  updateLinkMetrics(mqttLinkMetrics, mqttRuntime.connected(), millis());
  publishParentWifiStatus();
  updateDiagnostics();
  server.handleClient();
  handleSerialCommand();
  retryPendingCommands();

  const bool heartbeatDue = gatewayHeartbeat.update(millis());
  static bool wasMqttConnected = false;
  static ModuleType lastModule[2] = {};
  static bool lastOpto[2] = {};
  static bool candidateOpto[2] = {};
  static unsigned long candidateSince[2] = {};
  const unsigned long now = millis();
  bool optoChanged = false;
  bool moduleChanged = false;
  for (uint8_t i = 0; i < 2; ++i) {
    const auto &port = localPorts[i];
    const bool isSwitch = port.currentType == MOD_SWITCH_LIGHT || port.currentType == MOD_SWITCH_FAN;
    const bool opto = isSwitch && digitalRead(port.pinStatus) == LOW;
    moduleChanged |= lastModule[i] != port.currentType;
    lastModule[i] = port.currentType;
    finishLocalMqttCommand(i, opto, now);
    if (opto != candidateOpto[i]) {
      candidateOpto[i] = opto;
      candidateSince[i] = now;
    }
    if (candidateOpto[i] != lastOpto[i] && now - candidateSince[i] >= 30) {
      lastOpto[i] = candidateOpto[i];
      optoChanged = true;
    }
  }
  finishOutdoorCommands(millis());
  const bool outdoorUpdated = outdoorUpdatePending.exchange(false);
  static bool lastPublishedOutdoorOnline = false;
  bool outdoorOnline = false;
  for (int i = 0; i < nodeCount; ++i) {
    if (nodes[i].name == "NODE_2") {
      outdoorOnline = outdoorIsOnline(i);
      break;
    }
  }
  const bool outdoorConnectionChanged = outdoorOnline != lastPublishedOutdoorOnline;
  const bool mqttConnected = mqttRuntime.connected();
  const bool mqttSync = mqttConnected && !wasMqttConnected;
  wasMqttConnected = mqttConnected;
  if (mqttConnected) {
    if (mqttSync || heartbeatDue || optoChanged || moduleChanged) publishLocalMqttSnapshot(mqttSync);
    if (mqttSync || outdoorUpdated || outdoorConnectionChanged) {
      lastPublishedOutdoorOnline = outdoorOnline;
      publishOutdoorMqttSnapshot(mqttSync || outdoorConnectionChanged);
    }
  }

  // Cập nhật OLED mỗi 1 giây
  static unsigned long lastOledUpdate = 0;
  if (millis() - lastOledUpdate >= 1000) {
    lastOledUpdate = millis();
    updateOLED();
  }

  // Dọn dẹp bộ nhớ Node offline mỗi 30 giây
  static unsigned long lastCleanup = 0;
  if (millis() - lastCleanup >= 30000) {
    lastCleanup = millis();
    cleanupOfflineNodes();
  }
}
