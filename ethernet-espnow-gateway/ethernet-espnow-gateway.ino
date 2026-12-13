#include <SPI.h>
#include <ETH.h>
#include <WiFi.h>
#include <esp_now.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "secrets.h"

// --- Ethernet PHY Configuration ---
#define ETH_PHY_TYPE      ETH_PHY_DM9051
#define ETH_PHY_ADDR      1
#define ETH_PHY_CS        9
#define ETH_PHY_IRQ       8
#define ETH_PHY_RST       6
#define ETH_PHY_SPI_HOST  SPI2_HOST
#define ETH_PHY_SPI_SCK   7
#define ETH_PHY_SPI_MISO  3
#define ETH_PHY_SPI_MOSI  10

// --- Command Types (must match remote and slave) ---
#define CMD_TYPE_LED        0
#define CMD_TYPE_BLINDS     1
#define CMD_TYPE_HIFI       2
#define CMD_TYPE_DOOR       4
#define CMD_TYPE_HA_ACTION  5

// --- Global Variables ---
static bool eth_connected = false;
static bool discoveryPublished = false;

WiFiClient ethClient;
PubSubClient mqttClient(ethClient);
#define HA_DEVICE_ID "EEDA3BD32A70"

// *** ADDED: track bedroom LED absolute brightness (0..255) so we can publish a simple number ***
static int ormar_led_brightness = 0;

// --- ESP-NOW Data Structures (must be identical on all devices) ---
typedef struct {
    uint8_t messageType;
    uint8_t commandType;
    uint8_t targetID;
    uint8_t value;
    uint8_t subCommand;
    uint8_t sequenceNum;
} EspNowCommand;

typedef struct {
    uint8_t messageType;
    uint8_t deviceID;
    uint8_t commandTypeEcho;
    uint8_t currentValue;
    uint8_t sequenceNumAck;
} EspNowStateFeedback;

typedef struct {
    uint8_t messageType;
    uint8_t deviceID;
    float temperature;
    float humidity;
    uint32_t sensorReadID;
} EspNowSensorReport;

// --- MQTT Topics ---
// Topics for commands from Home Assistant to the gateway
#define MQTT_CMD_BLINDS     "home/blinds/living_room/set"
#define MQTT_CMD_LED        "home/light/living_room_led/set"
#define MQTT_CMD_HIFI       "home/switch/hifi_power/set"
// Topics for state updates from the gateway to Home Assistant
#define MQTT_STATE_BLINDS   "home/blinds/living_room/state"
#define MQTT_STATE_LED      "home/light/living_room_led/state"
#define MQTT_STATE_LED_BRIGHTNESS "home/light/living_room_led/brightness"
#define MQTT_STATE_HIFI     "home/switch/hifi_power/state"
#define MQTT_STATE_DOOR     "home/binary_sensor/living_room_balcony_door/state"
#define MQTT_SENSOR_TEMP    "home/sensor/living_room_temp/state"
#define MQTT_SENSOR_HUMID   "home/sensor/living_room_humid/state"
// Topic for commands from Bedroom remote (via gateway) to ESPHome
#define BEDROOM_ESPHOME_BLINDS_CMD "ormar/blinds/command"
#define BEDROOM_ESPHOME_LED_CMD    "ormar/light/ormar_led/command"
#define BEDROOM_ESPHOME_HA_ACTION  "gateway/action/trigger"

uint8_t sequenceCounter = 0;

// --- Helper function to add ESP-NOW peers ---
void addPeer(const uint8_t *mac_addr) {
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, mac_addr, 6);
    peerInfo.channel = 1;
    peerInfo.encrypt = true;
    memcpy(peerInfo.lmk, ESP_NOW_ENCRYPTION_KEY, 16);
    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.printf("Failed to add peer: %02x:%02x:%02x:%02x:%02x:%02x\n",
                     mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
    } else {
        Serial.printf("Added peer: %02x:%02x:%02x:%02x:%02x:%02x\n",
                     mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
    }
}

// --- Network and MQTT Functions ---
void WiFiEvent(WiFiEvent_t event) {
    switch (event) {
        case ARDUINO_EVENT_ETH_START:
            ETH.setHostname("esp32-ethernet-gateway");
            break;
        case ARDUINO_EVENT_ETH_GOT_IP:
            eth_connected = true;
            if (!mqttClient.connected()) reconnectMQTT();
            break;
        case ARDUINO_EVENT_ETH_DISCONNECTED:
        case ARDUINO_EVENT_ETH_STOP:
            eth_connected = false;
            break;
    }
}

void reconnectMQTT() {
    while (!mqttClient.connected()) {
        Serial.print("Attempting MQTT connection...");
        String clientId = "ETHGateway-";
        clientId += String(HA_DEVICE_ID);

        if (mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD)) {
            Serial.println("connected");
            mqttClient.publish("status/eth_gateway", "online", true);
            
            // Subscribe to command topics from Home Assistant
            mqttClient.subscribe(MQTT_CMD_BLINDS);
            mqttClient.subscribe(MQTT_CMD_LED);
            mqttClient.subscribe(MQTT_CMD_HIFI);
            Serial.println("Subscribed to MQTT command topics");
            
            // Publish Home Assistant discovery
            publishHomeAssistantDiscovery();
        } else {
            Serial.print("failed, rc=");
            Serial.print(mqttClient.state());
            Serial.println(" try again in 5 seconds");
            delay(5000);
        }
    }
}

void publishHomeAssistantDiscovery() {
    if (discoveryPublished) return;
    
    Serial.println("Publishing Home Assistant discovery");

    JsonDocument deviceDoc;
    deviceDoc["identifiers"][0] = HA_DEVICE_ID;
    deviceDoc["name"] = "Living Room Gateway";
    deviceDoc["model"] = "ETH-EVO1";
    deviceDoc["manufacturer"] = "DIY IoT";
    deviceDoc["sw_version"] = "1.0";

    // 1. Blinds
    JsonDocument blindsDoc;
    blindsDoc["name"] = "Living Room Blinds";
    blindsDoc["unique_id"] = String(HA_DEVICE_ID) + "_blinds";
    blindsDoc["command_topic"] = MQTT_CMD_BLINDS;
    blindsDoc["state_topic"] = MQTT_STATE_BLINDS;
    blindsDoc["payload_open"] = "OPEN";
    blindsDoc["payload_close"] = "CLOSE";
    blindsDoc["payload_stop"] = "STOP";
    blindsDoc["device"] = deviceDoc.as<JsonObject>();
    char blindsBuffer[512];
    serializeJson(blindsDoc, blindsBuffer);
    mqttClient.publish("homeassistant/cover/living_room_blinds/config", blindsBuffer, true);

    // 2. LED Light
    JsonDocument ledDoc;
    ledDoc["name"] = "Living Room LED";
    ledDoc["unique_id"] = String(HA_DEVICE_ID) + "_led";
    ledDoc["command_topic"] = MQTT_CMD_LED;
    ledDoc["state_topic"] = MQTT_STATE_LED;
    ledDoc["brightness_command_topic"] = MQTT_CMD_LED;
    ledDoc["brightness_state_topic"] = MQTT_STATE_LED_BRIGHTNESS;
    ledDoc["brightness_scale"] = 255;
    ledDoc["device"] = deviceDoc.as<JsonObject>();
    char ledBuffer[512];
    serializeJson(ledDoc, ledBuffer);
    mqttClient.publish("homeassistant/light/living_room_led/config", ledBuffer, true);

    // 3. HiFi Switch
    JsonDocument hifiDoc;
    hifiDoc["name"] = "HiFi Power";
    hifiDoc["unique_id"] = String(HA_DEVICE_ID) + "_hifi";
    hifiDoc["command_topic"] = MQTT_CMD_HIFI;
    hifiDoc["state_topic"] = MQTT_STATE_HIFI;
    hifiDoc["payload_on"] = "ON";
    hifiDoc["payload_off"] = "OFF";
    hifiDoc["device"] = deviceDoc.as<JsonObject>();
    char hifiBuffer[512];
    serializeJson(hifiDoc, hifiBuffer);
    mqttClient.publish("homeassistant/switch/living_room_hifi/config", hifiBuffer, true);

    // 4. Door Sensor
    JsonDocument doorDoc;
    doorDoc["name"] = "Living Room Balcony Door";
    doorDoc["unique_id"] = String(HA_DEVICE_ID) + "_balcony_door";
    doorDoc["state_topic"] = MQTT_STATE_DOOR;
    doorDoc["payload_on"] = "OPEN";
    doorDoc["payload_off"] = "CLOSED";
    doorDoc["device_class"] = "door";
    doorDoc["device"] = deviceDoc.as<JsonObject>();
    char doorBuffer[512];
    serializeJson(doorDoc, doorBuffer);
    mqttClient.publish("homeassistant/binary_sensor/living_room_balcony_door/config", doorBuffer, true);

    // 5. Temperature Sensor
    JsonDocument tempDoc;
    tempDoc["name"] = "Living Room Temperature";
    tempDoc["unique_id"] = String(HA_DEVICE_ID) + "_temp";
    tempDoc["state_topic"] = MQTT_SENSOR_TEMP;
    tempDoc["unit_of_measurement"] = "°C";
    tempDoc["device_class"] = "temperature";
    tempDoc["device"] = deviceDoc.as<JsonObject>();
    char tempBuffer[512];
    serializeJson(tempDoc, tempBuffer);
    mqttClient.publish("homeassistant/sensor/living_room_temperature/config", tempBuffer, true);

    // 6. Humidity Sensor
    JsonDocument humidDoc;
    humidDoc["name"] = "Living Room Humidity";
    humidDoc["unique_id"] = String(HA_DEVICE_ID) + "_humid";
    humidDoc["state_topic"] = MQTT_SENSOR_HUMID;
    humidDoc["unit_of_measurement"] = "%";
    humidDoc["device_class"] = "humidity";
    humidDoc["device"] = deviceDoc.as<JsonObject>();
    char humidBuffer[512];
    serializeJson(humidDoc, humidBuffer);
    mqttClient.publish("homeassistant/sensor/living_room_humidity/config", humidBuffer, true);

    discoveryPublished = true;
    Serial.println("Discovery messages published");
}

// --- Main Logic: Translating between protocols ---

// MQTT Message Callback - This handles commands from Home Assistant
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    char message[length + 1];
    memcpy(message, payload, length);
    message[length] = '\0';

    EspNowCommand espCmd;
    espCmd.messageType = 0;
    espCmd.targetID = 1;
    espCmd.subCommand = 0;
    espCmd.sequenceNum = sequenceCounter++;

    // A pointer to hold the destination MAC address
    const uint8_t* destination_mac = nullptr;

    // Determine the destination MAC based on the topic
    if (strcmp(topic, MQTT_CMD_BLINDS) == 0) {
        espCmd.commandType = CMD_TYPE_BLINDS;
        destination_mac = LIVING_ROOM_SLAVE_MAC;
        
        if (strcmp(message, "OPEN") == 0) espCmd.value = 1;
        else if (strcmp(message, "CLOSE") == 0) espCmd.value = 2;
        else if (strcmp(message, "STOP") == 0) espCmd.value = 0;
        else {
            Serial.printf("BLINDS: Unknown command payload: %s\n", message);
            return;
        }
        Serial.printf("Received MQTT command for blinds. Sending via ESP-NOW to slave.\n");
    }
    else if (strcmp(topic, MQTT_CMD_LED) == 0) {
        espCmd.commandType = CMD_TYPE_LED;
        destination_mac = LIVING_ROOM_SLAVE_MAC;

        StaticJsonDocument<200> doc;
        DeserializationError error = deserializeJson(doc, message);
        if (!error) {
            if (doc.containsKey("state")) {
                if (strcmp(doc["state"], "ON") == 0) {
                    espCmd.value = doc.containsKey("brightness") ? doc["brightness"].as<int>() : 255;
                } else {
                    espCmd.value = 0;
                }
            } else if (doc.containsKey("brightness")) {
                espCmd.value = doc["brightness"].as<int>();
            }
        } else {
            if (strcmp(message, "ON") == 0) espCmd.value = 255;
            else if (strcmp(message, "OFF") == 0) espCmd.value = 0;
            else espCmd.value = atoi(message);
        }
        Serial.printf("Received MQTT command for LED. Sending via ESP-NOW with value: %d\n", espCmd.value);
    }
    else if (strcmp(topic, MQTT_CMD_HIFI) == 0) {
        espCmd.commandType = CMD_TYPE_HIFI;
        destination_mac = LIVING_ROOM_SLAVE_MAC;
        espCmd.value = (strcmp(message, "ON") == 0) ? 1 : 0;
        Serial.printf("Received MQTT command for HiFi. Sending via ESP-NOW.\n");
    }
    else {
        Serial.printf("Unknown command topic: %s\n", topic);
        return;
    }

    // Send the ESP-NOW command to the determined destination
    if (destination_mac) {
        esp_err_t result = esp_now_send(destination_mac, (uint8_t *)&espCmd, sizeof(espCmd));
        if (result != ESP_OK) {
            Serial.printf("ESP-NOW send failed: %d\n", result);
        }
    } else {
        Serial.println("Error: No destination MAC address defined for this topic.");
    }
}

// ESP-NOW Receive Callback - Handles data from ALL ESP-NOW devices
void OnEspNowDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
    const uint8_t *mac_addr = info->src_addr;
    uint8_t messageType = incomingData[0];

    // Handle commands from the Bedroom Remote (type 0) and send to MQTT for ESPHome
    if (memcmp(mac_addr, BEDROOM_REMOTE_MAC, 6) == 0 && messageType == 0) {
        EspNowCommand cmd;
        if (len == sizeof(EspNowCommand)) {
            memcpy(&cmd, incomingData, sizeof(cmd));
            Serial.printf("Received command from Bedroom Remote: Type=%d, Value=%d\n", cmd.commandType, cmd.value);
            
            // --- MQTT Publishing for Bedroom Remote (ESPHome) ---
            switch (cmd.commandType) {
                case CMD_TYPE_BLINDS:
                    if (cmd.value == 1) {
                        mqttClient.publish(BEDROOM_ESPHOME_BLINDS_CMD, "OPEN", false);
                    } else if (cmd.value == 2) {
                        mqttClient.publish(BEDROOM_ESPHOME_BLINDS_CMD, "CLOSE", false);
                    } else if (cmd.value == 0) {
                        mqttClient.publish(BEDROOM_ESPHOME_BLINDS_CMD, "STOP", false);
                    }
                    Serial.println("Published command to Bedroom Blinds via MQTT.");
                    break;

                case CMD_TYPE_LED: {
                    // *** CHANGED: publish a plain number (0..255) instead of JSON brightness_step_pct ***
                    // Remote values: 20 => increase, 10 => decrease. We map to ~+20% and ~-10% steps of full scale.
                    if (cmd.value == 20) {
                        ormar_led_brightness += 51;    // +20% of 255 ≈ 51
                    } else if (cmd.value == 10) {
                        ormar_led_brightness -= 26;    // -10% of 255 ≈ 26
                    } else if (cmd.value == 0) {
                        // if you ever send 0 from remote, treat as OFF
                        ormar_led_brightness = 0;
                    }
                    if (ormar_led_brightness < 0)   ormar_led_brightness = 0;
                    if (ormar_led_brightness > 255) ormar_led_brightness = 255;

                    char numPayload[8];
                    snprintf(numPayload, sizeof(numPayload), "%d", ormar_led_brightness);
                    mqttClient.publish(BEDROOM_ESPHOME_LED_CMD, numPayload, false);
                    Serial.printf("Published Bedroom LED numeric brightness: %d\n", ormar_led_brightness);
                    break;
                }

                case CMD_TYPE_HA_ACTION: // Assumed this is for a specific action
                    if (cmd.value == 1) {
                        mqttClient.publish(BEDROOM_ESPHOME_HA_ACTION, "all_lights_off", false);
                    }
                    break;
            }
        }
    }
    // Handle state feedback from Living Room Slave (type 3)
    else if (memcmp(mac_addr, LIVING_ROOM_SLAVE_MAC, 6) == 0 && messageType == 3) {
        if (len == sizeof(EspNowStateFeedback)) {
            EspNowStateFeedback stateFeedback;
            memcpy(&stateFeedback, incomingData, len);
            Serial.printf("Received State from Living Room Controler: Type=%d, Value=%d\n", stateFeedback.commandTypeEcho, stateFeedback.currentValue);
            
            switch (stateFeedback.commandTypeEcho) {
                case CMD_TYPE_LED:
                    {
                        const char* state = (stateFeedback.currentValue > 0) ? "ON" : "OFF";
                        mqttClient.publish(MQTT_STATE_LED, state, true);
                        char brightnessStr[4];
                        snprintf(brightnessStr, sizeof(brightnessStr), "%d", stateFeedback.currentValue);
                        mqttClient.publish(MQTT_STATE_LED_BRIGHTNESS, brightnessStr, true);
                        Serial.printf("Published LED state: %s, brightness: %d\n", state, stateFeedback.currentValue);
                    }
                    break;

                case CMD_TYPE_BLINDS:
                    if (stateFeedback.currentValue == 0) {
                        mqttClient.publish(MQTT_STATE_BLINDS, "stopped", true);
                    } else if (stateFeedback.currentValue == 1) {
                        mqttClient.publish(MQTT_STATE_BLINDS, "opening", true);
                    } else if (stateFeedback.currentValue == 2) {
                        mqttClient.publish(MQTT_STATE_BLINDS, "closing", true);
                    }
                    Serial.printf("Published Blinds state: %d\n", stateFeedback.currentValue);
                    break;

                case CMD_TYPE_HIFI:
                    mqttClient.publish(MQTT_STATE_HIFI, stateFeedback.currentValue ? "ON" : "OFF", true);
                    Serial.printf("Published HiFi state: %s\n", stateFeedback.currentValue ? "ON" : "OFF");
                    break;

                case CMD_TYPE_DOOR:
                    mqttClient.publish(MQTT_STATE_DOOR, stateFeedback.currentValue ? "OPEN" : "CLOSED", true);
                    Serial.printf("Published Door state: %s\n", stateFeedback.currentValue ? "OPEN" : "CLOSED");
                    break;
            }
        }
    }
    // Handle sensor reports from Living Room Slave (type 4)
    else if (memcmp(mac_addr, LIVING_ROOM_SLAVE_MAC, 6) == 0 && messageType == 4) {
        if (len == sizeof(EspNowSensorReport)) {
            EspNowSensorReport sensorReport;
            memcpy(&sensorReport, incomingData, len);
            Serial.printf("Received Sensor Data from Living Room Controler: Temp=%.1fC, Hum=%.1f%%\n", sensorReport.temperature, sensorReport.humidity);
            
            char tempStr[8];
            snprintf(tempStr, sizeof(tempStr), "%.1f", sensorReport.temperature);
            mqttClient.publish(MQTT_SENSOR_TEMP, tempStr, true);

            char humidStr[8];
            snprintf(humidStr, sizeof(humidStr), "%.1f", sensorReport.humidity);
            mqttClient.publish(MQTT_SENSOR_HUMID, humidStr, true);
        }
    }
}

// ESP-NOW Send Callback (Corrected signature for latest ESP32 core)
void OnEspNowDataSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
    if (status == ESP_NOW_SEND_SUCCESS) {
        Serial.println("ESP-NOW Send Success");
    } else {
        Serial.println("ESP-NOW Send FAIL");
    }
}

// --- Setup and Loop ---
void setup() {
    Serial.begin(115200);
    Serial.println("ESP32-C3 Ethernet Gateway Starting");

    WiFi.onEvent(WiFiEvent);
    Serial.println("Initializing Ethernet...");
    ETH.begin(ETH_PHY_TYPE, ETH_PHY_ADDR, ETH_PHY_CS, ETH_PHY_IRQ, ETH_PHY_RST, ETH_PHY_SPI_HOST, ETH_PHY_SPI_SCK, ETH_PHY_SPI_MISO, ETH_PHY_SPI_MOSI);

    mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
    mqttClient.setCallback(mqttCallback);
    mqttClient.setBufferSize(512);

    WiFi.mode(WIFI_STA);
    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed. Restarting...");
        ESP.restart();
    }
    // Add both the bedroom remote and living room controler as peers
    addPeer(BEDROOM_REMOTE_MAC);
    addPeer(LIVING_ROOM_SLAVE_MAC);

    esp_now_register_recv_cb(OnEspNowDataRecv);
    esp_now_register_send_cb(OnEspNowDataSent);
    Serial.println("Gateway initialization complete");
}

void loop() {
    if (eth_connected) {
        if (!mqttClient.connected()) reconnectMQTT();
        mqttClient.loop();
    }
    static unsigned long lastEthCheck = 0;
    if (millis() - lastEthCheck > 5000) {
        lastEthCheck = millis();
        if (eth_connected && !ETH.linkUp()) {
            Serial.println("Ethernet link down! Restarting...");
            ESP.restart();
        }
    }
    delay(10);
}
