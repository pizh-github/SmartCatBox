#include <Arduino.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>

#include "config.h"
#include "vl6180x.h"
#include "web_page.h"

// 所有可配置项见 config.h

struct Config {
  String mode = "auto";          // auto / manual / off
  int manualSpeed = 50;          // %
  int lowSpeed = 20;             // 自动待机低速 %
  int highSpeed = 100;           // 自动高速 %
  int catSpeed = 0;              // 猫在位时风速 %（0=停，可设低速）
  int thresholdMm = 150;         // 距离阈值 mm
  uint32_t leaveDelayMs = 20000; // 离开延时 15~30s
  uint32_t highDurationMs = 180000; // 高速持续 3~5min
  uint32_t debounceMs = 400;     // 猫在位状态去抖
  uint32_t sampleIntervalMs = 100; // 传感器采样周期
};

enum class AutoState : uint8_t { IDLE, CAT_PRESENT, LEAVE_DELAY, BOOST };

static Config cfg;
static VL6180X sensor(Wire);
static WebServer server(HTTP_PORT);

static bool apMode = false;
static uint32_t rebootAt = 0;

// OTA 升级状态
static bool otaStarted = false;
static bool otaUploadOk = false;
static size_t otaUploadSize = 0;

// 遥测日志开关（默认由 config.h 的 LOG_TELEMETRY_DEFAULT_ENABLED 决定）
static bool telemetryEnabled = (LOG_TELEMETRY_DEFAULT_ENABLED != 0);
static uint32_t lastTelemetryMs = 0;

// 传感器与测距状态
static bool sensorPresent = false;
static bool rangeValid = false;
static bool sensorWasValid = false;
static int lastRawDistance = -1;
static int filteredDistance = -1;
static int lastValidDistance = -1;
static uint8_t lastRangeStatus = 0xFF;
static const char *rangeErrorText = "none";
static const char *lastLoggedRangeError = "none";
static uint32_t lastValidMs = 0;
static uint32_t lastSampleMs = 0;
static int filterBuf[3] = {0, 0, 0};
static int filterCount = 0;
static int filterPos = 0;

// 猫检测与状态机
static bool catCandidate = false;
static bool catStable = false;
static uint32_t catCandidateSince = 0;
static AutoState autoState = AutoState::IDLE;
static uint32_t stateSince = 0;

// 风扇实际输出
static int currentFanPct = -1;

// 日志环形缓冲
static String logRing[LOG_CAPACITY];
static int logHead = 0;
static int logCount = 0;

// ---------------------------------------------------------------------------
// 日志
// ---------------------------------------------------------------------------
static void addLog(const String &message) {
  String line = "[" + String(millis() / 1000.0, 1) + "s] " + message;
  Serial.println(line);
  logRing[logHead] = line;
  logHead = (logHead + 1) % LOG_CAPACITY;
  if (logCount < LOG_CAPACITY) logCount++;
}

// ---------------------------------------------------------------------------
// 配置读写
// ---------------------------------------------------------------------------
static void loadConfig() {
  cfg.mode = DEFAULT_MODE;
  cfg.manualSpeed = DEFAULT_MANUAL_SPEED;
  cfg.lowSpeed = DEFAULT_LOW_SPEED;
  cfg.highSpeed = DEFAULT_HIGH_SPEED;
  cfg.catSpeed = DEFAULT_CAT_SPEED;
  cfg.thresholdMm = DEFAULT_THRESHOLD_MM;
  cfg.leaveDelayMs = DEFAULT_LEAVE_DELAY_MS;
  cfg.highDurationMs = DEFAULT_HIGH_DURATION_MS;
  cfg.debounceMs = DEFAULT_DEBOUNCE_MS;
  cfg.sampleIntervalMs = DEFAULT_SAMPLE_INTERVAL_MS;

  if (cfg.mode != "auto" && cfg.mode != "manual" && cfg.mode != "off") {
    cfg.mode = "auto";
  }
}

static bool validateConfig(const Config &c, String &error) {
  if (c.mode != "auto" && c.mode != "manual" && c.mode != "off") {
    error = "mode 必须是 auto / manual / off";
    return false;
  }
  auto inRange = [](long v, long lo, long hi) { return v >= lo && v <= hi; };
  if (!inRange(c.manualSpeed, 0, 100) || !inRange(c.lowSpeed, 0, 100) ||
      !inRange(c.highSpeed, 0, 100) || !inRange(c.catSpeed, 0, 100)) {
    error = "风速必须在 0~100 之间";
    return false;
  }
  if (!inRange(c.thresholdMm, 10, 500)) {
    error = "距离阈值必须在 10~500 mm 之间";
    return false;
  }
  if (!inRange(c.leaveDelayMs, 1000, 600000)) {
    error = "离开延时必须在 1~600 秒之间";
    return false;
  }
  if (!inRange(c.highDurationMs, 1000, 3600000)) {
    error = "高速持续时间必须在 1~3600 秒之间";
    return false;
  }
  if (!inRange(c.debounceMs, 50, 5000)) {
    error = "检测去抖必须在 50~5000 ms 之间";
    return false;
  }
  if (!inRange(c.sampleIntervalMs, 50, 1000)) {
    error = "采样周期必须在 50~1000 ms 之间";
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// 风扇 PWM（NPN 反相）
// 目标风量 pct% -> 风扇 PWM 线高电平占空比 pct%
//             -> ESP32 输出高电平占空比 (100-pct)%
// ---------------------------------------------------------------------------
static void fanWriteDuty(uint8_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_FAN_PWM, duty);
#else
  ledcWrite(FAN_PWM_CHANNEL, duty);
#endif
}

static void fanInit() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_FAN_PWM, FAN_PWM_FREQ, FAN_PWM_RESOLUTION);
#else
  ledcSetup(FAN_PWM_CHANNEL, FAN_PWM_FREQ, FAN_PWM_RESOLUTION);
  ledcAttachPin(PIN_FAN_PWM, FAN_PWM_CHANNEL);
#endif
  fanWriteDuty(255);  // ESP 高电平 -> 三极管导通 -> 风扇 0%
  currentFanPct = 0;
}

static void fanWritePercent(int pct) {
  pct = constrain(pct, 0, 100);
  if (pct == currentFanPct) return;

  // 四舍五入计算反相后的 ESP32 占空比
  int duty = ((100 - pct) * 255 + 50) / 100;
  duty = constrain(duty, 0, 255);
  fanWriteDuty(static_cast<uint8_t>(duty));
  currentFanPct = pct;
}

// ---------------------------------------------------------------------------
// 传感器
// ---------------------------------------------------------------------------
static int medianOfFilter() {
  if (filterCount == 0) return -1;
  int values[3];
  int n = 0;
  for (int i = 0; i < filterCount; i++) values[n++] = filterBuf[i];
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      if (values[j] < values[i]) {
        int tmp = values[i];
        values[i] = values[j];
        values[j] = tmp;
      }
    }
  }
  if (n == 1) return values[0];
  if (n == 2) return (values[0] + values[1]) / 2;
  return values[1];
}

static String scanI2CBus() {
  String found;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      if (found.length() > 0) found += ", ";
      char buf[8];
      snprintf(buf, sizeof(buf), "0x%02X", addr);
      found += buf;
    }
  }
  return found;
}

static void setupSensor() {
  // Wire.begin 内部已启用 I2C 上拉；若模块没有板载上拉，建议再外接 4.7kΩ 到 3.3V
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(I2C_CLOCK_HZ);
  sensor.setTimeout(SENSOR_TIMEOUT_MS);

  String found = scanI2CBus();
  addLog("启动 I2C 扫描：" + (found.length() > 0 ? found : String("未发现任何设备")));

  sensorPresent = sensor.init();
  if (sensorPresent) {
    addLog("VL6180X 初始化成功（I2C 0x29）");
  } else {
    if (found.indexOf("0x29") >= 0) {
      addLog("I2C 上发现 0x29，但 VL6180X 初始化失败，请检查供电电压和模块型号");
    } else {
      addLog("未检测到 VL6180X：请测量模块 VCC-GND 是否有 3.3V，确认 GND 共地、SDA=GPIO1、SCL=GPIO0");
    }
  }
}

static void sampleSensor(uint32_t now) {
  if (!sensorPresent) return;

  uint8_t raw = 255;
  uint8_t status = 0xFF;
  bool timeout = false;
  bool busErr = false;
  bool responded = false;

  for (int attempt = 0; attempt < SENSOR_READ_ATTEMPTS; attempt++) {
    raw = sensor.readRangeSingle();
    timeout = sensor.timeoutOccurred();
    busErr = sensor.busErrorOccurred();
    status = sensor.rangeStatus();
    if (!timeout && !busErr) {
      responded = true;
      break;
    }
    if (busErr && attempt + 1 < SENSOR_READ_ATTEMPTS) {
      // 尝试恢复 I2C 总线，再重新开始一次测量
      Wire.end();
      delay(2);
      Wire.begin(PIN_SDA, PIN_SCL);
      Wire.setClock(I2C_CLOCK_HZ);
      delay(5);
      continue;
    }
    break;
  }

  lastRangeStatus = status;

  bool ok = responded && status == 0;
  if (ok) {
    rangeErrorText = "none";
    lastRawDistance = raw;
    lastValidDistance = raw;
    lastValidMs = now;
    filterBuf[filterPos] = raw;
    filterPos = (filterPos + 1) % 3;
    if (filterCount < 3) filterCount++;
    filteredDistance = medianOfFilter();
    rangeValid = true;

    if (!sensorWasValid) {
      addLog("测距恢复正常，距离 " + String(filteredDistance) + " mm");
      sensorWasValid = true;
    }
  } else {
    rangeValid = false;
    String reason;
    if (timeout) {
      rangeErrorText = "timeout";
      reason = "读取超时";
    } else if (busErr) {
      rangeErrorText = "i2c_error";
      reason = "I2C 通信失败";
    } else {
      rangeErrorText = "range_status";
      reason = "状态码 " + String(status);
    }
    if (strcmp(rangeErrorText, lastLoggedRangeError) != 0) {
      addLog("测距无效（" + reason + "）");
      lastLoggedRangeError = rangeErrorText;
    }
    if (sensorWasValid) {
      sensorWasValid = false;
    }
  }
}

static void updateCatDetection(uint32_t now) {
  bool rawCat = rangeValid && filteredDistance >= 0 &&
                filteredDistance <= cfg.thresholdMm;

  if (rawCat != catCandidate) {
    catCandidate = rawCat;
    catCandidateSince = now;
  }

  if (catCandidate != catStable && (now - catCandidateSince) >= cfg.debounceMs) {
    catStable = catCandidate;
    if (catStable) {
      addLog("检测到猫（距离 " + String(filteredDistance) + " mm）");
    } else {
      addLog("猫已离开");
    }
  }
}

// ---------------------------------------------------------------------------
// 自动状态机
// ---------------------------------------------------------------------------
static const char *stateName() {
  if (cfg.mode == "off") return "OFF";
  if (cfg.mode == "manual") return "MANUAL";
  if (!sensorPresent) return "NO_SENSOR";
  switch (autoState) {
    case AutoState::CAT_PRESENT:
      return "AUTO_CAT";
    case AutoState::LEAVE_DELAY:
      return "AUTO_DELAY";
    case AutoState::BOOST:
      return "AUTO_HIGH";
    case AutoState::IDLE:
    default:
      return "AUTO_LOW";
  }
}

static const char *stateNameCN() {
  if (cfg.mode == "off") return "关闭";
  if (cfg.mode == "manual") return "手动";
  if (!sensorPresent) return "无传感器";
  switch (autoState) {
    case AutoState::CAT_PRESENT:
      return "猫在位";
    case AutoState::LEAVE_DELAY:
      return "离开延时";
    case AutoState::BOOST:
      return "高速排风";
    case AutoState::IDLE:
    default:
      return "低速待机";
  }
}

static void setAutoState(AutoState next, uint32_t now, const char *logText) {
  if (autoState == next) return;
  autoState = next;
  stateSince = now;
  if (logText) addLog(logText);
}

static void applyControl(uint32_t now) {
  if (cfg.mode == "off") {
    fanWritePercent(0);
    return;
  }
  if (cfg.mode == "manual") {
    fanWritePercent(cfg.manualSpeed);
    return;
  }

  // 自动模式
  if (catStable) {
    setAutoState(AutoState::CAT_PRESENT, now, "进入猫在位状态");
    fanWritePercent(cfg.catSpeed);
    return;
  }

  switch (autoState) {
    case AutoState::CAT_PRESENT:
      setAutoState(AutoState::LEAVE_DELAY, now, "开始离开延时");
      fanWritePercent(cfg.lowSpeed);
      break;

    case AutoState::LEAVE_DELAY:
      if (now - stateSince >= cfg.leaveDelayMs) {
        setAutoState(AutoState::BOOST, now, "离开延时结束，开始高速排风");
        fanWritePercent(cfg.highSpeed);
      } else {
        fanWritePercent(cfg.lowSpeed);
      }
      break;

    case AutoState::BOOST:
      if (now - stateSince >= cfg.highDurationMs) {
        setAutoState(AutoState::IDLE, now, "高速排风结束，回到低速");
        fanWritePercent(cfg.lowSpeed);
      } else {
        fanWritePercent(cfg.highSpeed);
      }
      break;

    case AutoState::IDLE:
    default:
      fanWritePercent(cfg.lowSpeed);
      break;
  }
}

// ---------------------------------------------------------------------------
// JSON 辅助
// ---------------------------------------------------------------------------
static void fillConfigJson(JsonObject c) {
  c["mode"] = cfg.mode;
  c["manualSpeed"] = cfg.manualSpeed;
  c["lowSpeed"] = cfg.lowSpeed;
  c["highSpeed"] = cfg.highSpeed;
  c["catSpeed"] = cfg.catSpeed;
  c["thresholdMm"] = cfg.thresholdMm;
  c["leaveDelaySec"] = cfg.leaveDelayMs / 1000;
  c["highDurationSec"] = cfg.highDurationMs / 1000;
  c["debounceMs"] = cfg.debounceMs;
  c["sampleIntervalMs"] = cfg.sampleIntervalMs;
}

static void sendJson(int code, JsonDocument &doc) {
  String out;
  out.reserve(1024);
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(code, "application/json; charset=utf-8", "");
  const size_t chunkSize = 1024;
  for (size_t offset = 0; offset < out.length(); offset += chunkSize) {
    size_t len = out.length() - offset;
    if (len > chunkSize) len = chunkSize;
    server.sendContent(out.c_str() + offset, len);
    delay(1);
  }
}

static void sendError(int code, const String &message) {
  JsonDocument doc;
  doc["ok"] = false;
  doc["error"] = message;
  sendJson(code, doc);
}

static void logTelemetry();

static String jsonEscape(const String &input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); i++) {
    char c = input[i];
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else if (c == '\t') {
      out += "\\t";
    } else if (static_cast<unsigned char>(c) < 0x20) {
      out += ' ';
    } else {
      out += c;
    }
  }
  return out;
}

static String currentIp() {
  return apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}

static void buildStatus(JsonDocument &doc) {
  uint32_t now = millis();
  bool sensorOk = sensorPresent && lastValidMs != 0 && (now - lastValidMs) < 2000;

  doc["ok"] = true;
  doc["version"] = FW_VERSION;
  doc["distanceMm"] = (rangeValid || lastValidDistance >= 0) ? (rangeValid ? filteredDistance : lastValidDistance) : -1;
  doc["rawDistanceMm"] = lastRawDistance;
  doc["rangeValid"] = rangeValid;
  doc["rangeStatus"] = lastRangeStatus;
  doc["rangeError"] = rangeErrorText;
  doc["sensorPresent"] = sensorPresent;
  doc["sensorOk"] = sensorOk;
  doc["lastValidAgeMs"] = (lastValidMs == 0) ? -1L : static_cast<long>(now - lastValidMs);
  doc["catPresent"] = catStable;
  doc["catCandidate"] = catCandidate;
  doc["state"] = stateName();
  doc["mode"] = cfg.mode;
  doc["fanPct"] = currentFanPct;
  doc["fanPinDuty"] = ((100 - currentFanPct) * 255 + 50) / 100;
  doc["thresholdMm"] = cfg.thresholdMm;
  doc["sampleIntervalMs"] = cfg.sampleIntervalMs;
  doc["uptimeMs"] = now;
  doc["apMode"] = apMode;
  doc["telemetryEnabled"] = telemetryEnabled;
  doc["telemetryIntervalMs"] = LOG_TELEMETRY_INTERVAL_MS;
  doc["logCapacity"] = LOG_CAPACITY;
  doc["wifiStatus"] = static_cast<int>(WiFi.status());
  doc["staticIp"] = static_cast<bool>(USE_STATIC_IP);
  doc["wifiSsid"] = apMode ? String(AP_SSID) : WiFi.SSID();
  doc["ip"] = currentIp();
  doc["rssi"] = apMode ? 0 : WiFi.RSSI();

  JsonObject c = doc["config"].to<JsonObject>();
  fillConfigJson(c);
}

// ---------------------------------------------------------------------------
// HTTP 处理
// ---------------------------------------------------------------------------
static void handleRoot() {
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html; charset=utf-8", "");

  const size_t total = strlen_P(INDEX_HTML);
  const size_t chunkSize = 1024;
  size_t offset = 0;
  while (offset < total) {
    size_t len = total - offset;
    if (len > chunkSize) len = chunkSize;
    server.sendContent_P(INDEX_HTML + offset, len);
    offset += len;
    delay(2);
  }
}

static void handleStatus() {
  JsonDocument doc;
  buildStatus(doc);
  sendJson(200, doc);
}

static void handleGetConfig() {
  JsonDocument doc;
  doc["ok"] = true;
  JsonObject c = doc["config"].to<JsonObject>();
  fillConfigJson(c);
  sendJson(200, doc);
}

static bool readJsonBody(JsonDocument &doc) {
  if (!server.hasArg("plain")) return false;
  if (server.arg("plain").length() == 0) return false;
  DeserializationError error = deserializeJson(doc, server.arg("plain"));
  return !error;
}

static void handleConfig() {
  JsonDocument doc;
  if (!readJsonBody(doc)) {
    sendError(400, "请求体不是有效 JSON");
    return;
  }

  Config next = cfg;

  if (!doc["mode"].isNull()) {
    String m = doc["mode"] | "";
    if (m.length() == 0) {
      sendError(400, "mode 格式错误");
      return;
    }
    next.mode = m;
  }
  if (!doc["manualSpeed"].isNull()) next.manualSpeed = doc["manualSpeed"] | next.manualSpeed;
  if (!doc["lowSpeed"].isNull()) next.lowSpeed = doc["lowSpeed"] | next.lowSpeed;
  if (!doc["highSpeed"].isNull()) next.highSpeed = doc["highSpeed"] | next.highSpeed;
  if (!doc["catSpeed"].isNull()) next.catSpeed = doc["catSpeed"] | next.catSpeed;
  if (!doc["thresholdMm"].isNull()) next.thresholdMm = doc["thresholdMm"] | next.thresholdMm;
  if (!doc["leaveDelaySec"].isNull()) {
    int sec = doc["leaveDelaySec"] | static_cast<int>(next.leaveDelayMs / 1000);
    next.leaveDelayMs = static_cast<uint32_t>(sec) * 1000UL;
  }
  if (!doc["highDurationSec"].isNull()) {
    int sec = doc["highDurationSec"] | static_cast<int>(next.highDurationMs / 1000);
    next.highDurationMs = static_cast<uint32_t>(sec) * 1000UL;
  }
  if (!doc["debounceMs"].isNull()) next.debounceMs = doc["debounceMs"] | next.debounceMs;
  if (!doc["sampleIntervalMs"].isNull()) next.sampleIntervalMs = doc["sampleIntervalMs"] | next.sampleIntervalMs;

  String error;
  if (!validateConfig(next, error)) {
    sendError(400, error);
    return;
  }

  bool wasAuto = (cfg.mode == "auto");
  cfg = next;

  if (cfg.mode == "auto" && !wasAuto) {
    autoState = AutoState::IDLE;
    stateSince = millis();
  }
  addLog("配置已更新：mode=" + cfg.mode + "，阈值=" + String(cfg.thresholdMm) +
         "mm，低速=" + String(cfg.lowSpeed) + "%，高速=" + String(cfg.highSpeed) +
         "%，猫在位=" + String(cfg.catSpeed) + "%，离开延时=" +
         String(cfg.leaveDelayMs / 1000) + "s，高速持续=" +
         String(cfg.highDurationMs / 1000) + "s，去抖=" + String(cfg.debounceMs) +
         "ms，采样=" + String(cfg.sampleIntervalMs) + "ms");
  applyControl(millis());

  JsonDocument out;
  buildStatus(out);
  sendJson(200, out);
}

static void handleFan() {
  JsonDocument doc;
  if (!readJsonBody(doc)) {
    sendError(400, "请求体不是有效 JSON");
    return;
  }

  bool hasMode = !doc["mode"].isNull();
  bool hasSpeed = !doc["speed"].isNull();
  if (!hasMode && !hasSpeed) {
    sendError(400, "需要 mode 或 speed 字段");
    return;
  }

  String newMode = cfg.mode;
  int newSpeed = cfg.manualSpeed;

  if (hasMode) {
    newMode = doc["mode"] | "";
    if (newMode != "auto" && newMode != "manual" && newMode != "off") {
      sendError(400, "mode 必须是 auto / manual / off");
      return;
    }
  }
  if (hasSpeed) {
    int speed = doc["speed"] | -1;
    if (speed < 0 || speed > 100) {
      sendError(400, "speed 必须在 0~100 之间");
      return;
    }
    newSpeed = speed;
    if (!hasMode) newMode = "manual";
  }

  bool wasAuto = (cfg.mode == "auto");
  cfg.mode = newMode;
  cfg.manualSpeed = newSpeed;

  if (cfg.mode == "auto" && !wasAuto) {
    autoState = AutoState::IDLE;
    stateSince = millis();
  }
  addLog("模式/风速已更新：mode=" + cfg.mode + "，手动风速=" + String(cfg.manualSpeed) + "%");
  applyControl(millis());

  JsonDocument out;
  buildStatus(out);
  sendJson(200, out);
}

static void handleLogs() {
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json; charset=utf-8", "");

  String buf;
  buf.reserve(1200);
  buf = "{\"ok\":true,\"count\":" + String(logCount) +
        ",\"capacity\":" + String(LOG_CAPACITY) + ",\"logs\":[";
  int start = (logHead - logCount + LOG_CAPACITY) % LOG_CAPACITY;
  for (int i = 0; i < logCount; i++) {
    if (i > 0) buf += ",";
    buf += "\"";
    buf += jsonEscape(logRing[(start + i) % LOG_CAPACITY]);
    buf += "\"";
    if (buf.length() >= 1024) {
      server.sendContent(buf);
      buf = "";
      delay(1);
    }
  }
  buf += "]}";
  server.sendContent(buf);
  delay(1);
}

static void handleTelemetry() {
  JsonDocument doc;
  if (!readJsonBody(doc)) {
    sendError(400, "请求体不是有效 JSON");
    return;
  }
  if (doc["enabled"].isNull()) {
    sendError(400, "需要 enabled 字段（true/false）");
    return;
  }
  telemetryEnabled = doc["enabled"] | false;
  lastTelemetryMs = millis();
  addLog(String("遥测日志已") + (telemetryEnabled ? "开启" : "关闭"));
  if (telemetryEnabled) logTelemetry();

  JsonDocument out;
  buildStatus(out);
  sendJson(200, out);
}

static void handleI2cScan() {
  JsonDocument doc;
  doc["ok"] = true;
  JsonArray addresses = doc["addresses"].to<JsonArray>();
  String found;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      addresses.add(addr);
      if (found.length() > 0) found += ", ";
      char buf[8];
      snprintf(buf, sizeof(buf), "0x%02X", addr);
      found += buf;
    }
  }
  addLog("I2C 扫描完成：" + (found.length() > 0 ? found : String("未发现设备（检查 3.3V 供电、共地和 SDA/SCL 接线）")));
  sendJson(200, doc);
}

static void handleWifiScan() {
  JsonDocument doc;
  doc["ok"] = true;
  JsonArray networks = doc["networks"].to<JsonArray>();

  int n = WiFi.scanNetworks();
  for (int i = 0; i < n && i < 30; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    JsonObject item = networks.add<JsonObject>();
    item["ssid"] = ssid;
    item["rssi"] = WiFi.RSSI(i);
    item["open"] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
  }
  WiFi.scanDelete();
  sendJson(200, doc);
}

static void handleOtaUpload() {
  HTTPUpload &upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    otaStarted = false;
    otaUploadOk = false;
    otaUploadSize = 0;
    addLog("开始接收 OTA 固件：" + upload.filename);
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
      addLog("OTA 初始化失败：" + String(Update.errorString()));
    } else {
      otaStarted = true;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (otaStarted) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        addLog("OTA 写入失败：" + String(Update.errorString()));
        Update.abort();
        otaStarted = false;
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (otaStarted) {
      if (Update.end(true)) {
        otaUploadOk = true;
        otaUploadSize = upload.totalSize;
        addLog("OTA 固件接收完成：" + String(upload.totalSize) + " 字节");
      } else {
        addLog("OTA 完成失败：" + String(Update.errorString()));
        Update.abort();
      }
    }
    otaStarted = false;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaStarted = false;
    otaUploadOk = false;
    addLog("OTA 上传被中止");
  }
}

static void handleOtaFinish() {
  if (!otaUploadOk) {
    sendError(500, "OTA 升级失败：" + String(Update.errorString()));
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  doc["size"] = otaUploadSize;
  doc["message"] = "固件上传完成，设备即将重启";
  sendJson(200, doc);
  addLog("OTA 上传成功：" + String(otaUploadSize) + " 字节，1.5 秒后重启");
  rebootAt = millis() + 1500;
}

static void handleReboot() {
  addLog("收到 HTTP 重启请求");
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(200, doc);
  rebootAt = millis() + 500;
}

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------
static volatile uint32_t wifiDisconnectSeq = 0;
static volatile int wifiDisconnectReason = 0;
static uint32_t wifiDisconnectLoggedSeq = 0;

static const char *wifiReasonText(int reason) {
  switch (reason) {
    case 2: return "AUTH_EXPIRE";
    case 3: return "AUTH_LEAVE";
    case 4: return "ASSOC_EXPIRE";
    case 8: return "ASSOC_LEAVE";
    case 14: return "MIC_FAILURE";
    case 15: return "4WAY_HANDSHAKE_TIMEOUT";
    case 16: return "GROUP_KEY_UPDATE_TIMEOUT";
    case 17: return "IE_IN_4WAY_DIFFERS";
    case 18: return "GROUP_CIPHER_INVALID";
    case 19: return "PAIRWISE_CIPHER_INVALID";
    case 20: return "AKMP_INVALID";
    case 24: return "CIPHER_SUITE_REJECTED";
    case 200: return "BEACON_TIMEOUT";
    case 201: return "NO_AP_FOUND";
    case 202: return "AUTH_FAIL";
    case 203: return "ASSOC_FAIL";
    case 204: return "HANDSHAKE_TIMEOUT";
    case 205: return "CONNECTION_FAIL";
    default: return "UNKNOWN";
  }
}

static const char *wifiReasonHint(int reason) {
  switch (reason) {
    case 2:
    case 14:
    case 15:
    case 202:
    case 204:
      return "（通常是 Wi-Fi 密码错误或认证失败）";
    case 3:
    case 4:
    case 8:
      return "（AP 断开连接，可能信号弱或路由器主动踢出）";
    case 200:
    case 201:
      return "（没找到 AP 或信号太弱）";
    case 203:
    case 205:
      return "（关联/连接失败，检查距离、信道和路由器设置）";
    default:
      return "";
  }
}

static void logWifiDisconnectEvents() {
  if (wifiDisconnectSeq == 0 || wifiDisconnectSeq == wifiDisconnectLoggedSeq) return;
  wifiDisconnectLoggedSeq = wifiDisconnectSeq;
  int reason = wifiDisconnectReason;
  addLog("Wi-Fi 断开事件：reason=" + String(reason) + " (" +
         wifiReasonText(reason) + ")" + wifiReasonHint(reason));
}

static const char *wifiStatusText(wl_status_t status) {
  switch (status) {
    case WL_IDLE_STATUS:
      return "IDLE";
    case WL_NO_SSID_AVAIL:
      return "NO_SSID_AVAIL（找不到该 SSID）";
    case WL_SCAN_COMPLETED:
      return "SCAN_COMPLETED";
    case WL_CONNECTED:
      return "CONNECTED";
    case WL_CONNECT_FAILED:
      return "CONNECT_FAILED（密码错误或认证失败）";
    case WL_CONNECTION_LOST:
      return "CONNECTION_LOST";
    case WL_DISCONNECTED:
      return "DISCONNECTED";
    default:
      return "UNKNOWN";
  }
}

static void logWifiDiagnostics(const String &targetSsid) {
  int n = WiFi.scanNetworks();
  bool found = false;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == targetSsid) {
      found = true;
      int enc = static_cast<int>(WiFi.encryptionType(i));
      const char *encName = "未知";
      if (enc == WIFI_AUTH_OPEN) encName = "开放";
      else if (enc == WIFI_AUTH_WEP) encName = "WEP";
      else if (enc == WIFI_AUTH_WPA_PSK) encName = "WPA-PSK";
      else if (enc == WIFI_AUTH_WPA2_PSK) encName = "WPA2-PSK";
      else if (enc == WIFI_AUTH_WPA_WPA2_PSK) encName = "WPA/WPA2-PSK";
      else if (enc == WIFI_AUTH_WPA3_PSK) encName = "WPA3-PSK";
      else if (enc == WIFI_AUTH_WPA2_WPA3_PSK) encName = "WPA2/WPA3-PSK";
      addLog("扫描到目标 Wi-Fi：RSSI " + String(WiFi.RSSI(i)) + " dBm，信道 " +
             String(WiFi.channel(i)) + "，加密类型 " + String(enc) + " (" + encName + ")");
    }
  }
  if (!found) {
    addLog("未扫描到目标 Wi-Fi，请确认 SSID 正确、路由器为 2.4GHz 且未隐藏");
  }
  WiFi.scanDelete();
}

static void setupWifi() {
  String ssid = WIFI_SSID;
  String pass = WIFI_PASSWORD;

  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      wifiDisconnectReason = static_cast<int>(info.wifi_sta_disconnected.reason);
      wifiDisconnectSeq++;
    }
  });

  if (ssid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("SmartCatBox");
    WiFi.setSleep(false);
#if USE_STATIC_IP
    if (!WiFi.config(IPAddress(STATIC_IP), IPAddress(STATIC_GATEWAY),
                     IPAddress(STATIC_SUBNET), IPAddress(STATIC_DNS))) {
      addLog("静态 IP 配置失败，改用 DHCP");
    } else {
      addLog("使用静态 IP：" + IPAddress(STATIC_IP).toString() +
             "，网关：" + IPAddress(STATIC_GATEWAY).toString());
    }
#endif
    addLog("开始连接 Wi-Fi：" + ssid);
    WiFi.begin(ssid.c_str(), pass.c_str());

    uint32_t start = millis();
    wl_status_t lastStatus = WL_IDLE_STATUS;
    while (WiFi.status() != WL_CONNECTED &&
           (millis() - start) < WIFI_CONNECT_TIMEOUT_MS) {
      wl_status_t st = WiFi.status();
      if (st != lastStatus) {
        lastStatus = st;
        addLog(String("Wi-Fi 状态：") + wifiStatusText(st));
      }
      delay(100);
      yield();
    }

    if (WiFi.status() == WL_CONNECTED) {
      apMode = false;
      addLog("Wi-Fi 已连接：" + ssid + "，IP " + WiFi.localIP().toString());
#if USE_STATIC_IP
      addLog("固定 IP 为 " + IPAddress(STATIC_IP).toString() +
             "，如页面打不开请确认电脑与路由器处于同一网段");
#endif
      if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("http", "tcp", 80);
        addLog("mDNS 已启动：http://" + String(MDNS_HOSTNAME) + ".local");
      }
      return;
    }

    addLog("Wi-Fi 连接失败：" + ssid + "，状态=" + wifiStatusText(WiFi.status()));
#if USE_STATIC_IP
    addLog("若怀疑固定 IP 与路由器网段不一致，可先把 USE_STATIC_IP 改为 0 测试 DHCP");
#endif
    logWifiDiagnostics(ssid);
  }

  apMode = true;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(AP_IP), IPAddress(AP_GATEWAY), IPAddress(AP_SUBNET));
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  addLog("热点已启动：" + String(AP_SSID) + " / " + String(AP_PASSWORD) +
         "，地址 http://" + WiFi.softAPIP().toString());
}

// ---------------------------------------------------------------------------
// 详细日志
// ---------------------------------------------------------------------------
static void logBootSummary() {
  addLog("引脚配置：SCL=GPIO" + String(PIN_SCL) + "，SDA=GPIO" + String(PIN_SDA) +
         "，风扇PWM=GPIO" + String(PIN_FAN_PWM));
  addLog("PWM 配置：" + String(FAN_PWM_FREQ) + "Hz，分辨率 " +
         String(FAN_PWM_RESOLUTION) + " 位，通道 " + String(FAN_PWM_CHANNEL));
  addLog("默认参数：mode=" + cfg.mode + "，手动=" + String(cfg.manualSpeed) +
         "%，低速=" + String(cfg.lowSpeed) + "%，高速=" + String(cfg.highSpeed) +
         "%，猫在位=" + String(cfg.catSpeed) + "%，阈值=" + String(cfg.thresholdMm) +
         "mm，离开延时=" + String(cfg.leaveDelayMs / 1000) + "s，高速持续=" +
         String(cfg.highDurationMs / 1000) + "s，去抖=" + String(cfg.debounceMs) +
         "ms，采样=" + String(cfg.sampleIntervalMs) + "ms");
  addLog("Wi-Fi 配置：SSID=" + String(WIFI_SSID) +
         "，固定IP=" + String(USE_STATIC_IP ? "开启" : "关闭"));
  if (LOG_TELEMETRY_INTERVAL_MS > 0) {
    addLog("遥测日志间隔：" + String(LOG_TELEMETRY_INTERVAL_MS) +
           "ms，默认状态：" + String(telemetryEnabled ? "开启" : "关闭"));
  }
}

static void logTelemetry() {
  String msg = "[遥测] 距离=";
  if (!sensorPresent) {
    msg += "无传感器";
  } else if (rangeValid) {
    msg += String(filteredDistance) + "mm(原始" + String(lastRawDistance) + "mm)";
  } else {
    msg += "无效(状态码" + String(lastRangeStatus) + ",原因=" + String(rangeErrorText) + ")";
  }
  msg += "，猫=" + String(catStable ? "在位" : "无");
  msg += "，状态=" + String(stateNameCN()) + "(" + stateName() + ")";
  msg += "，风速=" + String(currentFanPct) + "%(GPIO占空比=" +
         String(((100 - currentFanPct) * 255 + 50) / 100) + "/255)";
  addLog(msg);
}

// ---------------------------------------------------------------------------
// Arduino 入口
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);

  loadConfig();
  fanInit();
  setupSensor();

  addLog("固件启动 v" + String(FW_VERSION));
  addLog("I2C 状态：" + String(sensorPresent ? "VL6180X 在线" : "未发现 VL6180X"));
  logBootSummary();

  setupWifi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/index.html", HTTP_GET, handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handleConfig);
  server.on("/api/fan", HTTP_POST, handleFan);
  server.on("/api/logs", HTTP_GET, handleLogs);
  server.on("/api/i2c-scan", HTTP_GET, handleI2cScan);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  server.on("/api/ota", HTTP_POST, handleOtaFinish, handleOtaUpload);
  server.on("/api/telemetry", HTTP_POST, handleTelemetry);
  server.on("/api/reboot", HTTP_POST, handleReboot);

  server.onNotFound([]() {
    sendError(404, "接口不存在");
  });

  server.begin();
  stateSince = millis();
  lastSampleMs = millis();
  lastTelemetryMs = millis();
  addLog("HTTP 服务已启动，端口 " + String(HTTP_PORT));
  applyControl(millis());
}

void loop() {
  server.handleClient();

  uint32_t now = millis();
  logWifiDisconnectEvents();

  if (sensorPresent && (now - lastSampleMs) >= cfg.sampleIntervalMs) {
    sampleSensor(now);
    lastSampleMs = millis();
    updateCatDetection(lastSampleMs);
  }

  static uint32_t lastControlMs = 0;
  if ((now - lastControlMs) >= 50) {
    lastControlMs = now;
    applyControl(now);
  }

#if LOG_TELEMETRY_INTERVAL_MS > 0
  if (telemetryEnabled && (now - lastTelemetryMs) >= LOG_TELEMETRY_INTERVAL_MS) {
    lastTelemetryMs = now;
    logTelemetry();
  }
#endif

  if (rebootAt != 0 && static_cast<int32_t>(now - rebootAt) >= 0) {
    Serial.println("重启中…");
    delay(100);
    ESP.restart();
  }
}
