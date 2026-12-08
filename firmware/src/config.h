#ifndef CONFIG_H
#define CONFIG_H

// ================= 1. Wi-Fi 配置 =================
const char* FIRMWARE_BUILD_ID = "phase1-mqtt-wifi-recovery";

#if __has_include("secrets.h")
#include "secrets.h"
#else
const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";
#endif

// The Arduino core retries by itself after most disconnect reasons but gives
// up for good after some (for example AUTH_FAIL). Once it has been quiet this
// long without a connection, the firmware starts a new attempt itself.
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;
// Once associated, give DHCP this long (from association) to hand out an
// address before restarting the connection.
const unsigned long WIFI_DHCP_GRACE_MS = 30000;
// Wi-Fi disconnect events are summarised in one serial line at most this often.
const unsigned long WIFI_EVENT_LOG_INTERVAL_MS = 30000;
// Modem sleep (the Arduino default) is a common cause of ESP32 stations
// missing multicast (mDNS) traffic and becoming unreachable on some routers.
// The board is USB powered, so keep the radio awake. Set to false to restore
// the core default if power draw matters more than reachability.
const bool WIFI_DISABLE_MODEM_SLEEP = true;

// ================= 2. 硬件/引脚配置 =================
const int I2C_SDA_PIN = 21;
const int I2C_SCL_PIN = 22;
const uint8_t DAC_I2C_ADDRESS = 0x59;
const int CPU_OUTPUT_CHANNEL = 0;  // GP8413 channel 0
const int MEM_OUTPUT_CHANNEL = 1;  // GP8413 channel 1
const int UPDATE_INTERVAL = 1000;  // 串口打印频率 (ms)
const unsigned long HEALTH_LOG_INTERVAL_MS = 30000; // Periodic "Health:" serial line
const int METRIC_TIMEOUT_MS = 5000; // No data timeout before output starts returning to 0
const int STALE_DECAY_INTERVAL_MS = 50;
const int STALE_DECAY_STEP = 1;

// ================= 3. 网络接口配置 =================
const char* MDNS_HOSTNAME = "resmon"; 
const unsigned long MDNS_RETRY_INTERVAL_MS = 30000; // Retry if mDNS failed to start

// ================= 4. MQTT Broker 配置 =================
const int MQTT_BROKER_PORT = 1883;
const char* CPU_TOPIC = "resmon/cpu";
const char* MEM_TOPIC = "resmon/mem";

#endif
