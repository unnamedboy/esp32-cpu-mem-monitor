#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <PicoMQTT.h>
#include <esp_system.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include <Wire.h>
#include <DFRobot_GP8XXX.h>
#include "metric_conversion.h"

constexpr size_t DEBUG_LOG_MAX_CHARS = 192;
void printDebugFormatted(const char* format, ...);

// PicoMQTT broker that logs client connects/disconnects and tracks how many
// clients are connected, so the serial log shows when the daemon drops off.
class MonitorMqttServer : public PicoMQTT::Server {
public:
    using PicoMQTT::Server::Server;

    size_t connectedClients() const { return clientCount; }

protected:
    void on_connected(const char* clientId) override {
        ++clientCount;
        printDebugFormatted("MQTT client connected: %s (clients=%u)", clientId, (unsigned)clientCount);
    }

    void on_disconnected(const char* clientId) override {
        if (clientCount > 0) {
            --clientCount;
        }
        printDebugFormatted("MQTT client disconnected: %s (clients=%u)", clientId, (unsigned)clientCount);
    }

private:
    size_t clientCount = 0;
};

WiFiServer mqttTcpServer(MQTT_BROKER_PORT);
MonitorMqttServer mqtt(mqttTcpServer);
int currentCpuDacValue = 0;
int currentMemDacValue = 0;
unsigned long lastDacChangeTime = 0;
unsigned long lastCpuMetricTime = 0;
unsigned long lastMemMetricTime = 0;
unsigned long lastStaleDecayTime = 0;
DFRobot_GP8413 dac(DAC_I2C_ADDRESS);
bool dacPresent = false;

// Wi-Fi state. The event callback runs on the Wi-Fi task, so it only records
// values; all logging and recovery happens in loop().
volatile uint8_t lastWifiDisconnectReason = 0;
volatile uint32_t wifiDisconnectCount = 0;
volatile unsigned long lastWifiDisconnectEventTime = 0;
volatile unsigned long wifiAssociatedTime = 0;
volatile bool wifiAssociated = false;  // set after wifiAssociatedTime is written
bool wifiConfigured = false;
bool wifiWasConnected = false;
bool mdnsRunning = false;
unsigned long wifiLostTime = 0;
unsigned long lastWifiReconnectAttempt = 0;
unsigned long lastMdnsAttempt = 0;
unsigned long lastDisconnectLogTime = 0;
unsigned long lastHealthLogTime = 0;
uint32_t loggedDisconnectCount = 0;
uint32_t wifiReconnectAttempts = 0;

void printDebugLine(const char* message) {
    char buffer[DEBUG_LOG_MAX_CHARS + 1];
    strncpy(buffer, message, DEBUG_LOG_MAX_CHARS);
    buffer[DEBUG_LOG_MAX_CHARS] = '\0';
    Serial.println(buffer);
}

void printDebugFormatted(const char* format, ...) {
    va_list args;
    va_start(args, format);
    char buffer[DEBUG_LOG_MAX_CHARS + 1];
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.println(buffer);
}

void writeDacValue() {
    if (!dacPresent) {
        return;
    }

    uint16_t cpuMapped = (uint16_t)map(currentCpuDacValue, 0, 255, 0, 32767);
    uint16_t memMapped = (uint16_t)map(currentMemDacValue, 0, 255, 0, 32767);
    dac.setDACOutVoltage(cpuMapped, CPU_OUTPUT_CHANNEL);
    dac.setDACOutVoltage(memMapped, MEM_OUTPUT_CHANNEL);
}

void updateDacOutput() {
    if (millis() - lastDacChangeTime >= UPDATE_INTERVAL) {
        lastDacChangeTime = millis();
        writeDacValue();
        printDebugFormatted("DAC values: cpu=%d mem=%d", currentCpuDacValue, currentMemDacValue);
    }
}

void setCpuPercent(float percent) {
    currentCpuDacValue = percentToDacValue(percent);
    lastCpuMetricTime = millis();
    writeDacValue();
}

void setMemPercent(float percent) {
    currentMemDacValue = percentToDacValue(percent);
    lastMemMetricTime = millis();
    writeDacValue();
}

void decayStaleMetrics() {
    unsigned long now = millis();
    if (now - lastStaleDecayTime < STALE_DECAY_INTERVAL_MS) {
        return;
    }

    lastStaleDecayTime = now;
    bool changed = false;

    if (lastCpuMetricTime != 0 && now - lastCpuMetricTime > METRIC_TIMEOUT_MS && currentCpuDacValue != 0) {
        currentCpuDacValue = max(0, currentCpuDacValue - STALE_DECAY_STEP);
        changed = true;
    }

    if (lastMemMetricTime != 0 && now - lastMemMetricTime > METRIC_TIMEOUT_MS && currentMemDacValue != 0) {
        currentMemDacValue = max(0, currentMemDacValue - STALE_DECAY_STEP);
        changed = true;
    }

    if (changed) {
        writeDacValue();
    }
}

void handleMqttMetric(const char* topic, const char* payload) {
    float percent = 0.0f;
    if (!parsePercentPayload(payload, percent)) {
        return;
    }

    if (strcmp(topic, CPU_TOPIC) == 0) {
        setCpuPercent(percent);
    } else if (strcmp(topic, MEM_TOPIC) == 0) {
        setMemPercent(percent);
    }
}

const char* resetReasonName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_EXT: return "external pin";
        case ESP_RST_SW: return "software restart";
        case ESP_RST_PANIC: return "panic/exception";
        case ESP_RST_INT_WDT: return "interrupt watchdog";
        case ESP_RST_TASK_WDT: return "task watchdog";
        case ESP_RST_WDT: return "other watchdog";
        case ESP_RST_DEEPSLEEP: return "deep sleep wake";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "SDIO";
        default: return "unknown";
    }
}

const char* wifiStatusName(wl_status_t status) {
    switch (status) {
        case WL_CONNECTED: return "connected";
        case WL_NO_SSID_AVAIL: return "ssid-not-found";
        case WL_CONNECT_FAILED: return "connect-failed";
        case WL_CONNECTION_LOST: return "connection-lost";
        case WL_DISCONNECTED: return "disconnected";
        case WL_IDLE_STATUS: return "idle";
        default: return "other";
    }
}

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
            wifiAssociated = false;
            lastWifiDisconnectReason = info.wifi_sta_disconnected.reason;
            lastWifiDisconnectEventTime = millis();
            wifiDisconnectCount = wifiDisconnectCount + 1;
            break;
        case ARDUINO_EVENT_WIFI_STA_CONNECTED:
            wifiAssociatedTime = millis();
            wifiAssociated = true;
            break;
        default:
            break;
    }
}

// The ESP-IDF mDNS component registers its own Wi-Fi/IP event handlers: it
// goes quiet on disconnect and re-announces on the next GOT_IP by itself, so
// it is started once and never torn down with MDNS.end().
void startMdns() {
    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("mqtt", "tcp", MQTT_BROKER_PORT);
        mdnsRunning = true;
        printDebugFormatted("mDNS hostname: %s.local", MDNS_HOSTNAME);
    } else {
        printDebugFormatted("mDNS start failed; retrying in %lu s", MDNS_RETRY_INTERVAL_MS / 1000);
    }
}

// A failed connection attempt raises a disconnect event too, and while the AP
// is unreachable the core may retry every few seconds, so events are summarised
// at most once per WIFI_EVENT_LOG_INTERVAL_MS.
void logWifiDisconnectEvents(unsigned long now) {
    const uint32_t total = wifiDisconnectCount;
    if (total == loggedDisconnectCount) {
        return;
    }
    if (lastDisconnectLogTime != 0 && now - lastDisconnectLogTime < WIFI_EVENT_LOG_INTERVAL_MS) {
        return;
    }

    const uint8_t reason = lastWifiDisconnectReason;
    printDebugFormatted(
        "WiFi disconnect events: %u new (total %u), last reason %u (%s)",
        (unsigned)(total - loggedDisconnectCount),
        (unsigned)total,
        (unsigned)reason,
        WiFi.disconnectReasonName((wifi_err_reason_t)reason));
    loggedDisconnectCount = total;
    lastDisconnectLogTime = now;
}

// Called from loop(). Logs connect/disconnect transitions, keeps mDNS running,
// and restarts the connection when nothing else will. The Arduino core keeps
// retrying by itself after most disconnect reasons, but gives up for good
// after some (for example AUTH_FAIL, which a router reboot can cause), so once
// it has been quiet for WIFI_RECONNECT_INTERVAL_MS a new attempt is started.
void maintainWifi() {
    if (!wifiConfigured) {
        return;
    }

    const unsigned long now = millis();
    logWifiDisconnectEvents(now);

    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiWasConnected) {
            wifiWasConnected = true;
            if (wifiLostTime != 0) {
                printDebugFormatted("WiFi reconnected after %lu s", (now - wifiLostTime) / 1000);
            } else {
                printDebugLine("WiFi connected");
            }
            printDebugFormatted("IP address: %s RSSI: %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
        }
        if (!mdnsRunning && (lastMdnsAttempt == 0 || now - lastMdnsAttempt >= MDNS_RETRY_INTERVAL_MS)) {
            lastMdnsAttempt = now;
            startMdns();
        }
        return;
    }

    if (wifiWasConnected) {
        wifiWasConnected = false;
        wifiLostTime = now;
        lastWifiReconnectAttempt = now;
        printDebugFormatted("WiFi lost (status: %s)", wifiStatusName(WiFi.status()));
        return;
    }

    if (now - lastWifiDisconnectEventTime < WIFI_RECONNECT_INTERVAL_MS ||
        now - lastWifiReconnectAttempt < WIFI_RECONNECT_INTERVAL_MS) {
        return;  // the core (or our last attempt) is still working on it
    }

    // Associated but no IP yet: give DHCP its grace period, counted from
    // association. Both values come from onWifiEvent(), which writes the time
    // before the flag, so a true flag always comes with a current time.
    if (wifiAssociated && now - wifiAssociatedTime < WIFI_DHCP_GRACE_MS) {
        return;
    }

    lastWifiReconnectAttempt = now;
    ++wifiReconnectAttempts;
    // reconnect() reuses the station config already in RAM; unlike begin() it
    // does not call esp_wifi_set_config() on every attempt.
    WiFi.reconnect();
}

void logHealth() {
    const unsigned long now = millis();
    if (now - lastHealthLogTime < HEALTH_LOG_INTERVAL_MS) {
        return;
    }
    lastHealthLogTime = now;

    const bool connected = WiFi.status() == WL_CONNECTED;
    printDebugFormatted(
        "Health: up=%lus wifi=%s rssi=%d disconnects=%u reconnects=%u mdns=%s mqttClients=%u heap=%u minHeap=%u",
        now / 1000,
        wifiStatusName(WiFi.status()),
        connected ? WiFi.RSSI() : 0,
        (unsigned)wifiDisconnectCount,
        (unsigned)wifiReconnectAttempts,
        mdnsRunning ? "on" : "off",
        (unsigned)mqtt.connectedClients(),
        (unsigned)ESP.getFreeHeap(),
        (unsigned)ESP.getMinFreeHeap());
}

void setup() {
    Serial.begin(115200);
    printDebugFormatted("Build: %s", FIRMWARE_BUILD_ID);
    printDebugFormatted("Reset reason: %s", resetReasonName(esp_reset_reason()));
    printDebugFormatted(
        "Features: MQTT broker=enabled DAC=enabled WiFi modem sleep=%s",
        WIFI_DISABLE_MODEM_SLEEP ? "off" : "on");
    printDebugLine("Serial port: UART0 at 115200 bps");
    printDebugFormatted("I2C pins: SDA=%d SCL=%d DAC=0x%02X", I2C_SDA_PIN, I2C_SCL_PIN, DAC_I2C_ADDRESS);
    printDebugFormatted("DAC channels: CPU=%d MEM=%d", CPU_OUTPUT_CHANNEL, MEM_OUTPUT_CHANNEL);
    printDebugFormatted("Free heap: %u bytes", ESP.getFreeHeap());

    wifiConfigured = WIFI_SSID[0] != '\0';

    WiFi.onEvent(onWifiEvent);
    // Keep the station config in RAM only. Credentials come from secrets.h on
    // every boot, and this avoids NVS flash writes during reconnect attempts.
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    if (WIFI_DISABLE_MODEM_SLEEP) {
        WiFi.setSleep(false);
    }
    // Non-blocking: loop() reports the connection, starts mDNS and retries.
    // The MQTT listener binds to 0.0.0.0, so it can start before an IP exists.
    // WiFi.mode() above still runs without credentials: it brings up the
    // TCP/IP stack that the listener needs.
    if (wifiConfigured) {
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        lastWifiReconnectAttempt = millis();
        printDebugLine("WiFi connecting...");
    } else {
        printDebugLine("WIFI_SSID is empty: create firmware/src/secrets.h from secrets.example.h; WiFi disabled");
    }

    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
    if (dac.begin() == 0) {
        dacPresent = true;
        dac.setDACOutRange(DFRobot_GP8XXX::eOutputRange5V);
        dac.setDACOutVoltage(0, CPU_OUTPUT_CHANNEL);
        dac.setDACOutVoltage(0, MEM_OUTPUT_CHANNEL);
        printDebugLine("DAC initialized at 0x59 (0-5V)");
    } else {
        dacPresent = false;
        printDebugFormatted("DAC not found at 0x%02X; running without external DAC", DAC_I2C_ADDRESS);
    }

    mqtt.subscribe(CPU_TOPIC, handleMqttMetric);
    mqtt.subscribe(MEM_TOPIC, handleMqttMetric);
    mqtt.begin();

    printDebugLine("\n========== ESP32 CPU Monitor started ==========");
    printDebugLine("MQTT broker:");
    printDebugFormatted("   - Host: %s.local", MDNS_HOSTNAME);
    printDebugFormatted("   - Port: %d", MQTT_BROKER_PORT);
    printDebugFormatted("   - CPU topic: %s", CPU_TOPIC);
    printDebugFormatted("   - MEM topic: %s", MEM_TOPIC);
    printDebugLine("==============================================");
}

void loop() {
    maintainWifi();
    logHealth();
    mqtt.loop();
    decayStaleMetrics();
    updateDacOutput();
    yield();
}
