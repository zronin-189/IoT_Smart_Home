#include <WiFi.h>
#include <DHT.h>

// Định nghĩa các loại module hỗ trợ
enum ModuleType {
  MOD_NONE = 0,
  MOD_SWITCH_HIGH,  // Công tắc kích mức CAO (HIGH = Bật)
  MOD_DHT11,        // Cảm biến nhiệt độ & độ ẩm DHT11
  MOD_LDR,          // Cảm biến quang trở (chân DO)
};

// Cấu trúc quản lý mỗi cổng 5 chân
struct SmartPort {
  const char* name;
  uint8_t pinID;       // Chân 2: Đọc ADC nhận diện
  uint8_t pinStatus;   // Chân 3: trangthaitb (Opto Active LOW / LED)
  uint8_t pinControl;  // Chân 4: chandieukhien (Relay / DATA / DO)
  ModuleType currentType;
  bool isOn;           // Trạng thái điều khiển hiện tại (dùng cho công tắc)
  DHT* dht;            // Con trỏ đối tượng DHT11
};

// Giữ nguyên Cổng 1 (J3) và Cổng 2 (J4)
SmartPort ports[2] = {
  {"CONG 1 (J3)", 33, 16, 17, MOD_NONE, false, nullptr},
  {"CONG 2 (J4)", 32, 25, 18, MOD_NONE, false, nullptr}
};

// =========================================================================
// 1. ĐỌC ADC & NHẬN DIỆN LOẠI MODULE
// =========================================================================

int readSmoothADC(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < 20; i++) {
    sum += analogRead(pin);
    delayMicroseconds(200);
  }
  return sum / 20;
}

ModuleType detectModule(int adcVal) {
  if (adcVal < 300) return MOD_NONE;
  if (adcVal >= 650 && adcVal <= 1150) return MOD_SWITCH_HIGH;
  if (adcVal >= 2050 && adcVal <= 2550) return MOD_DHT11;
  if (adcVal >= 2750 && adcVal <= 3250) return MOD_LDR;
  return MOD_NONE;
}

// =========================================================================
// 2. HÀM ĐIỀU KHIỂN CÔNG TẮC (MỨC CAO & MỨC THẤP)
// =========================================================================

void setSwitchActiveHigh(SmartPort &p, bool turnOn) {
  digitalWrite(p.pinControl, turnOn ? HIGH : LOW);
  p.isOn = turnOn;
  Serial.printf(">> [Cong tac MUC CAO] %s -> %s (GPIO %d = %s)\n",
                p.name, turnOn ? "BAT" : "TAT", p.pinControl, turnOn ? "HIGH" : "LOW");
}

void controlPortSwitch(int portIndex, bool turnOn) {
  if (portIndex < 0 || portIndex >= 2) return;
  SmartPort &p = ports[portIndex];

  if (p.currentType == MOD_SWITCH_HIGH) {
    setSwitchActiveHigh(p, turnOn);
  } else {
    Serial.printf(">> Loi: %s khong phai la module Cong tac!\n", p.name);
  }
}

// =========================================================================
// 3. CẤU HÌNH CHÂN KHI CẮM / RÚT MODULE
// =========================================================================

void configurePort(int idx, ModuleType newType) {
  SmartPort &p = ports[idx];
  if (p.currentType == newType) return;

  // Dọn dẹp tài nguyên của module cũ
  if (p.dht != nullptr) {
    delete p.dht;
    p.dht = nullptr;
  }

  p.currentType = newType;
  p.isOn = false;
  Serial.printf("[%s] Thay doi module -> ", p.name);

  switch (newType) {
    case MOD_NONE:
      pinMode(p.pinStatus, INPUT);
      pinMode(p.pinControl, INPUT);
      Serial.println("TRONG (Chua cam)");
      break;

    case MOD_SWITCH_HIGH:
      pinMode(p.pinStatus, INPUT_PULLUP); // Kéo lên 3.3V nội: LOW = Opto bật
      pinMode(p.pinControl, OUTPUT);
      digitalWrite(p.pinControl, LOW);    // Mặc định TẮT an toàn
      Serial.println("CONG TAC MUC CAO");
      break;

    case MOD_DHT11:
      pinMode(p.pinStatus, OUTPUT);       // LED trạng thái
      digitalWrite(p.pinStatus, HIGH);
      p.dht = new DHT(p.pinControl, DHT11);
      p.dht->begin();
      Serial.println("CAM BIEN DHT11");
      break;

    case MOD_LDR:
      pinMode(p.pinStatus, OUTPUT);       // LED trạng thái
      pinMode(p.pinControl, INPUT);       // Đọc chân DO quang trở
      Serial.println("CAM BIEN QUANG TRO (DO)");
      break;

  }
}

// =========================================================================
// 5. NHẬN LỆNH TỪ SERIAL MONITOR
// =========================================================================

void handleSerialCommand() {
  if (Serial.available() > 0) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    cmd.toUpperCase();

    if      (cmd == "1 ON"  || cmd == "11") controlPortSwitch(0, true);
    else if (cmd == "1 OFF" || cmd == "10") controlPortSwitch(0, false);
    else if (cmd == "2 ON"  || cmd == "21") controlPortSwitch(1, true);
    else if (cmd == "2 OFF" || cmd == "20") controlPortSwitch(1, false);
    else if (cmd == "ALL ON" || cmd == "ON") {
      controlPortSwitch(0, true);
      controlPortSwitch(1, true);
    }
    else if (cmd == "ALL OFF" || cmd == "OFF") {
      controlPortSwitch(0, false);
      controlPortSwitch(1, false);
    }
    else {
      Serial.println(">> Lenh sai! Nhap: 1 ON/OFF (11/10), 2 ON/OFF (21/20), ALL ON, ALL OFF");
    }
  }
}

void setup() {
  Serial.begin(115200);
  
  WiFi.mode(WIFI_STA);
  WiFi.begin("Ten_WiFi_Cua_Ban", "Mat_Khau_WiFi");
  
  Serial.println("Khoi dong he thong Smart Hub 2 cong (J3, J4 - Opto Active LOW)...");
}

void loop() {
  handleSerialCommand();

  static unsigned long lastScan = 0;
  if (millis() - lastScan >= 2000) {
    lastScan = millis();

    for (int i = 0; i < 2; i++) {
      int adc = readSmoothADC(ports[i].pinID);
      ModuleType detected = detectModule(adc);
      configurePort(i, detected);

      Serial.printf("%s [ADC=%4d]: ", ports[i].name, adc);

      switch (ports[i].currentType) {
        case MOD_NONE:
          Serial.println("Trong");
          break;

        case MOD_SWITCH_HIGH: {
          // Kiểu cũ (Active LOW): đọc LOW nghĩa là tải đang hoạt động
          bool optoActive = (digitalRead(ports[i].pinStatus) == LOW);
          Serial.printf("Lenh = %s | Opto = %s\n",
                        ports[i].isOn ? "BAT" : "TAT",
                        optoActive ? "CO DIEN (1)" : "NGAT (0)");
          break;
        }

        case MOD_DHT11:
          if (ports[i].dht != nullptr) {
            float t = ports[i].dht->readTemperature();
            float h = ports[i].dht->readHumidity();
            if (isnan(t) || isnan(h)) {
              Serial.println("Loi doc DHT11");
            } else {
              Serial.printf("Nhiet do = %.1f C | Do am = %.1f %%\n", t, h);
            }
          }
          break;

        case MOD_LDR: {
          int lightRaw = digitalRead(ports[i].pinControl);
          digitalWrite(ports[i].pinStatus, !lightRaw);
          const char *light = (lightRaw == LOW) ? "SANG" : "TOI";
          Serial.printf("Quang tro = %s\n", light);
          break;
        }

      }
    }

    Serial.println("------------------------------------------------------------");
  }
}