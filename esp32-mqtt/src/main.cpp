#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "secrets.h"
#include "proto.h"

static const uint8_t LED_PIN = 2;

static const int END_DEVICE_RX = 27;
static const int END_DEVICE_TX = 26;
static const unsigned long END_DEVICE_BAUD = 9600;
static const unsigned long END_DEVICE_TIMEOUT_MS = 10000;

static const int CMD_RX = 34;
static const int CMD_TX = 25;
static const unsigned long CMD_BAUD = 9600;
static const uint16_t END_DEVICE_ID = 1;
static const unsigned long RSSI_PERIOD_MS = 5000;
static const unsigned long RSSI_AFTER_RX_MS = 100;
static const unsigned long RSSI_TIMEOUT_MS = 2000;

static const char *TOPIC_RSSI = "lora/rssi";
static const char *TOPIC_SNR = "lora/snr";
static const char *TOPIC_RSSI_FWD = "lora/rssi_fwd";
static const char *TOPIC_SNR_FWD = "lora/snr_fwd";
static const char *TOPIC_RSSI_FAIL = "lora/falhas";

static const char *TOPIC_STATUS = "esp32/status";
static const char *TOPIC_UPTIME = "esp32/uptime";
static const char *TOPIC_LED = "esp32/led";
static const char *TOPIC_ED_DIST = "end_device/distancia_cm";
static const char *TOPIC_ED_TEMP = "end_device/temperatura";
static const char *TOPIC_ED_HUM = "end_device/umidade";
static const char *TOPIC_ED_STATUS = "end_device/status";

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

unsigned long lastPublish = 0;
unsigned long lastReconnect = 0;
unsigned long lastEndDeviceMsg = 0;
bool endDeviceOnline = false;
String rxLine;

enum RssiState { RSSI_IDLE, RSSI_SCHEDULED, RSSI_WAITING };
RssiState rssiState = RSSI_IDLE;
unsigned long rssiAt = 0;
unsigned long lastRssiQuery = 0;
unsigned long rssiFails = 0;
lm::RssiScanner rssiScan;

void onMessage(char *topic, byte *payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  msg.toLowerCase();
  Serial.printf("[MQTT] %s = %s\n", topic, msg.c_str());

  if (String(topic) == TOPIC_LED) {
    digitalWrite(LED_PIN, (msg == "on" || msg == "1") ? HIGH : LOW);
  }
}

void connectWifi() {
  Serial.printf("[WiFi] conectando em %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.printf("\n[WiFi] OK, IP: %s\n", WiFi.localIP().toString().c_str());
}

bool connectMqtt() {
  Serial.printf("[MQTT] conectando em %s:%d ... ", MQTT_HOST, MQTT_PORT);

  if (mqtt.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASSWORD, TOPIC_STATUS, 0, true, "offline")) {
    Serial.println("OK");
    mqtt.publish(TOPIC_STATUS, "online", true);
    mqtt.subscribe(TOPIC_LED);

    mqtt.publish(TOPIC_ED_STATUS, endDeviceOnline ? "online" : "offline", true);
    return true;
  }
  Serial.printf("falhou (rc=%d)\n", mqtt.state());
  return false;
}

void publishNumber(const char *topic, JsonVariantConst v, int decimals) {
  if (v.isNull()) return;
  char buf[16];
  snprintf(buf, sizeof(buf), "%.*f", decimals, v.as<float>());
  mqtt.publish(topic, buf);
}

void setEndDeviceStatus(bool online) {
  if (online == endDeviceOnline) return;
  endDeviceOnline = online;
  Serial.printf("[end-device] %s\n", online ? "online" : "offline");
  if (mqtt.connected()) mqtt.publish(TOPIC_ED_STATUS, online ? "online" : "offline", true);
}

void handleEndDeviceLine(const String &line) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, line);
  if (err) {
    Serial.printf("[end-device] JSON invalido (%s): %s\n", err.c_str(), line.c_str());
    return;
  }
  Serial.printf("[end-device] <- %s\n", line.c_str());
  lastEndDeviceMsg = millis();
  setEndDeviceStatus(true);

  if (rssiState == RSSI_IDLE && millis() - lastRssiQuery >= RSSI_PERIOD_MS) {
    rssiState = RSSI_SCHEDULED;
    rssiAt = millis() + RSSI_AFTER_RX_MS;
  }

  if (!mqtt.connected()) return;
  publishNumber(TOPIC_ED_DIST, doc["d"], 1);
  publishNumber(TOPIC_ED_TEMP, doc["t"], 0);
  publishNumber(TOPIC_ED_HUM, doc["h"], 0);
}

void publishInt(const char *topic, long v) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%ld", v);
  mqtt.publish(topic, buf);
}

void pollRssi() {
  if (rssiState == RSSI_SCHEDULED && (long)(millis() - rssiAt) >= 0) {
    uint8_t req[16];
    size_t n = lm::buildRssiReq(req, END_DEVICE_ID);
    while (Serial1.available()) Serial1.read();
    rssiScan.reset();
    Serial1.write(req, n);
    lastRssiQuery = millis();
    rssiAt = millis() + RSSI_TIMEOUT_MS;
    rssiState = RSSI_WAITING;
    return;
  }
  if (rssiState != RSSI_WAITING) {
    while (Serial1.available()) Serial1.read();
    return;
  }

  lm::Rssi r;
  while (Serial1.available()) {
    if (!rssiScan.push((uint8_t)Serial1.read(), END_DEVICE_ID, r)) continue;
    rssiState = RSSI_IDLE;
    Serial.printf("[lora] RSSI ret=%d dBm fwd=%d dBm | SNR ret=%d dB fwd=%d dB | gw=%u\n",
                  r.rssiRet, r.rssiFwd, r.snrRet, r.snrFwd, r.gw);
    if (mqtt.connected()) {
      publishInt(TOPIC_RSSI, r.rssiRet);
      publishInt(TOPIC_SNR, r.snrRet);
      publishInt(TOPIC_RSSI_FWD, r.rssiFwd);
      publishInt(TOPIC_SNR_FWD, r.snrFwd);
    }
    return;
  }

  if ((long)(millis() - rssiAt) >= 0) {
    rssiState = RSSI_IDLE;
    rssiFails++;
    Serial.printf("[lora] 0xD5 sem resposta (falhas=%lu)\n", rssiFails);
    if (mqtt.connected()) publishInt(TOPIC_RSSI_FAIL, (long)rssiFails);
  }
}

void readEndDevice() {
  while (Serial2.available()) {
    char c = (char)Serial2.read();

    if (c == '{') {
      rxLine = "{";
    } else if (rxLine.length() == 0) {
      continue;
    } else if (c == '\n') {
      rxLine.trim();
      if (rxLine.length() > 0) handleEndDeviceLine(rxLine);
      rxLine = "";
    } else if (rxLine.length() < 128) {
      rxLine += c;
    } else {
      rxLine = "";
    }
  }
  if (endDeviceOnline && millis() - lastEndDeviceMsg > END_DEVICE_TIMEOUT_MS) setEndDeviceStatus(false);
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(END_DEVICE_BAUD, SERIAL_8N1, END_DEVICE_RX, END_DEVICE_TX);
  Serial1.begin(CMD_BAUD, SERIAL_8N1, CMD_RX, CMD_TX);
  pinMode(LED_PIN, OUTPUT);
  connectWifi();
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMessage);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWifi();

  readEndDevice();
  pollRssi();

  if (!mqtt.connected()) {
    if (millis() - lastReconnect > 5000) {
      lastReconnect = millis();
      connectMqtt();
    }
  } else {
    mqtt.loop();
    if (millis() - lastPublish > 5000) {
      lastPublish = millis();
      char buf[16];
      snprintf(buf, sizeof(buf), "%lu", millis() / 1000);
      mqtt.publish(TOPIC_UPTIME, buf);
    }
  }
}
