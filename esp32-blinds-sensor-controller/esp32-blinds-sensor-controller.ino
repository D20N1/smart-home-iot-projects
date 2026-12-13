#include <WiFi.h>
#include <esp_now.h>
#include "secrets.h"
#include "esp_wifi.h"
#include <DHT.h>

// Command types
#define CMD_TYPE_LED 0
#define CMD_TYPE_BLINDS 1
#define CMD_TYPE_HIFI 2
#define CMD_TYPE_DOOR 4

// Pin Definitions
#define BLINDS_UP_MOSFET_PIN 27
#define BLINDS_DOWN_MOSFET_PIN 26
#define LED_MOSFET_PIN 25  // Changed from PWM to simple digital control
#define HIFI_RELAY_MOSFET_PIN 32
#define DHT_PIN 4
#define DHT_TYPE DHT22
#define REED_SWITCH_PIN 35

// Configuration
const unsigned long DHT_READ_INTERVAL_MS = 900000;  // 15 minutes
const unsigned long REED_DEBOUNCE_DELAY_MS = 250;
const unsigned long BLINDS_MAX_RUN_TIME_MS = 60000; // 60 seconds max motor run
const unsigned long BLINDS_COOLDOWN_MS = 500;       // 500ms between commands

// Internal States
static uint8_t currentBlindsState = 0;  // 0=Stopped, 1=Up, 2=Down
static bool currentLEDState = false;    // Changed from dimmer value to simple on/off
static bool currentHiFiRelayState = false;
static bool currentDoorState = false;    // true=Open, false=Closed
static uint8_t myDeviceID = 1;           // Device identifier

// Global Objects
DHT dht(DHT_PIN, DHT_TYPE);

// ESP-NOW Data Structures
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

// Global Variables for Timers/States
unsigned long blindsMotorStartTime = 0;
unsigned long lastDHTReadTime = 0;
unsigned long lastBlindsChange = 0;
bool motorStoppedByTimeout = false;

// Function Declarations
void sendStateFeedback(uint8_t echoedCommandType, uint8_t currentStateValue, uint8_t echoedSequenceNum);
void sendSensorReport(float temp, float humid);
void controlBlindsMotor(uint8_t action);
void setLED(bool state);  // Changed to simple on/off
void controlHiFiRelay(bool state);
void readDHTAndSendReport();
void checkReedSwitchAndSendState();

// ESP-NOW Callbacks
void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
    if (status != ESP_NOW_SEND_SUCCESS) {
        Serial.printf("ESP-NOW send failed: %d\n", status);
    }
}

void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
    if (incomingData[0] == 0 && len == sizeof(EspNowCommand)) {
        EspNowCommand receivedCommand;
        memcpy(&receivedCommand, incomingData, sizeof(EspNowCommand));

        Serial.printf("RX CMD: Type:%d Val:%d Seq:%d\n",
                      receivedCommand.commandType,
                      receivedCommand.value,
                      receivedCommand.sequenceNum);

        if (receivedCommand.targetID != myDeviceID) {
            Serial.printf("Command for wrong ID: %d (mine: %d)\n", receivedCommand.targetID, myDeviceID);
            return;
        }

        switch (receivedCommand.commandType) {
            case CMD_TYPE_LED:
                setLED(receivedCommand.value != 0);  // Any non-zero value turns on
                sendStateFeedback(CMD_TYPE_LED, currentLEDState, receivedCommand.sequenceNum);
                break;
            case CMD_TYPE_BLINDS:
                controlBlindsMotor(receivedCommand.value);
                sendStateFeedback(CMD_TYPE_BLINDS, currentBlindsState, receivedCommand.sequenceNum);
                break;
            case CMD_TYPE_HIFI:
                controlHiFiRelay(receivedCommand.value == 1);
                sendStateFeedback(CMD_TYPE_HIFI, (uint8_t)currentHiFiRelayState, receivedCommand.sequenceNum);
                break;
            default:
                Serial.printf("Unknown command: %d\n", receivedCommand.commandType);
                break;
        }
    }
}

// State Feedback
void sendStateFeedback(uint8_t echoedCommandType, uint8_t currentStateValue, uint8_t echoedSequenceNum) {
    EspNowStateFeedback stateFeedback;
    stateFeedback.messageType = 3;
    stateFeedback.deviceID = myDeviceID;
    stateFeedback.commandTypeEcho = echoedCommandType;
    stateFeedback.currentValue = currentStateValue;
    stateFeedback.sequenceNumAck = echoedSequenceNum;

    esp_now_send(GATEWAY_MAC_ADDRESS, (uint8_t*)&stateFeedback, sizeof(stateFeedback));

    // Debug print
    const char* cmdName = "";
    switch(echoedCommandType) {
        case CMD_TYPE_LED: cmdName = "LED"; break;
        case CMD_TYPE_BLINDS: cmdName = "BLINDS"; break;
        case CMD_TYPE_HIFI: cmdName = "HIFI"; break;
        case CMD_TYPE_DOOR: cmdName = "DOOR"; break;
        default: cmdName = "UNKNOWN"; break;
    }
    Serial.printf("Sent STATE: %s=%d, Seq=%d\n", cmdName, currentStateValue, echoedSequenceNum);
}

// Sensor Report
void sendSensorReport(float temp, float humid) {
    EspNowSensorReport sensorReport;
    sensorReport.messageType = 4;
    sensorReport.deviceID = myDeviceID;
    sensorReport.temperature = temp;
    sensorReport.humidity = humid;
    sensorReport.sensorReadID = millis();

    esp_now_send(GATEWAY_MAC_ADDRESS, (uint8_t*)&sensorReport, sizeof(sensorReport));
    Serial.printf("Sent SENSOR: Temp=%.1fC, Hum=%.1f%%\n", temp, humid);
}

// Blinds Control with Protection
void controlBlindsMotor(uint8_t action) {
    // Ignore invalid actions
    if (action > 2) {
        Serial.println("BLINDS: Invalid action");
        return;
    }

    // Enforce cooldown period
    if (millis() - lastBlindsChange < BLINDS_COOLDOWN_MS) {
        Serial.println("BLINDS: Cooldown active - ignoring");
        return;
    }

    // Always stop current movement first
    digitalWrite(BLINDS_UP_MOSFET_PIN, LOW);
    digitalWrite(BLINDS_DOWN_MOSFET_PIN, LOW);
    delay(100); // Brief pause before direction change

    switch (action) {
        case 1: // UP
            Serial.println("BLINDS: Moving UP");
            digitalWrite(BLINDS_UP_MOSFET_PIN, HIGH);
            currentBlindsState = 1;
            blindsMotorStartTime = millis();
            motorStoppedByTimeout = false;
            break;
        case 2: // DOWN
            Serial.println("BLINDS: Moving DOWN");
            digitalWrite(BLINDS_DOWN_MOSFET_PIN, HIGH);
            currentBlindsState = 2;
            blindsMotorStartTime = millis();
            motorStoppedByTimeout = false;
            break;
        case 0: // STOP
            Serial.println("BLINDS: STOP command received");
            currentBlindsState = 0;
            blindsMotorStartTime = 0;
            motorStoppedByTimeout = false;
            break;
    }

    lastBlindsChange = millis();
}

// SIMPLE LED Control (on/off only)
void setLED(bool state) {
    digitalWrite(LED_MOSFET_PIN, state ? HIGH : LOW);
    currentLEDState = state;
    Serial.printf("LED: %s\n", state ? "ON" : "OFF");
}

// HiFi Control
void controlHiFiRelay(bool state) {
    digitalWrite(HIFI_RELAY_MOSFET_PIN, state ? HIGH : LOW);
    currentHiFiRelayState = state;
    Serial.printf("HiFi: %s\n", state ? "ON" : "OFF");
}

// Sensor Functions
void readDHTAndSendReport() {
    float temp_c = dht.readTemperature();
    float humidity = dht.readHumidity();

    if (!isnan(temp_c) && !isnan(humidity)) {
        Serial.printf("DHT: Temp=%.1fC, Hum=%.1f%%\n", temp_c, humidity);
        sendSensorReport(temp_c, humidity);
    } else {
        Serial.println("DHT read failed");
    }
}

void checkReedSwitchAndSendState() {
    static unsigned long lastDebounceTime = 0;
    static bool lastStableState = currentDoorState;
    bool currentReading = digitalRead(REED_SWITCH_PIN) == HIGH;

    if (currentReading != lastStableState) {
        lastDebounceTime = millis();
    }

    if ((millis() - lastDebounceTime) > REED_DEBOUNCE_DELAY_MS) {
        if (currentReading != currentDoorState) {
            currentDoorState = currentReading;
            sendStateFeedback(CMD_TYPE_DOOR, currentDoorState, 0);
            Serial.printf("DOOR: %s\n", currentDoorState ? "OPEN" : "CLOSED");
        }
    }
    lastStableState = currentReading;
}

void setup() {
    Serial.begin(115200);
    Serial.println("\n--- Starting Controller ---");

    // GPIO Setup
    pinMode(BLINDS_UP_MOSFET_PIN, OUTPUT);
    pinMode(BLINDS_DOWN_MOSFET_PIN, OUTPUT);
    digitalWrite(BLINDS_UP_MOSFET_PIN, LOW);
    digitalWrite(BLINDS_DOWN_MOSFET_PIN, LOW);
    
    // SIMPLE LED setup (digital output)
    pinMode(LED_MOSFET_PIN, OUTPUT);
    digitalWrite(LED_MOSFET_PIN, LOW); // Start with LED off
    
    pinMode(HIFI_RELAY_MOSFET_PIN, OUTPUT);
    digitalWrite(HIFI_RELAY_MOSFET_PIN, LOW);

    // Sensor Setup
    dht.begin();
    pinMode(REED_SWITCH_PIN, INPUT_PULLUP);
    currentDoorState = digitalRead(REED_SWITCH_PIN) == HIGH; // Initial read

    // WiFi & ESP-NOW Setup
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);
    WiFi.channel(1); // Fixed channel for ESP-NOW
    esp_wifi_set_max_tx_power(8); // Max TX power

    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed. Restarting...");
        delay(1000);
        ESP.restart();
    }

    esp_now_register_send_cb(OnDataSent);
    esp_now_register_recv_cb(OnDataRecv);

    // Add gateway peer
    esp_now_peer_info_t peerInfo;
    memset(&peerInfo, 0, sizeof(peerInfo));
    memcpy(peerInfo.peer_addr, GATEWAY_MAC_ADDRESS, 6);
    peerInfo.channel = 1;
    peerInfo.encrypt = true;
    memcpy(peerInfo.lmk, ESP_NOW_ENCRYPTION_KEY, 16);

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("Failed to add gateway peer. Restarting...");
        delay(1000);
        ESP.restart();
    }

    Serial.printf("--- Ready (ID: %d) ---\n", myDeviceID);

    // Initial State Reports
    sendStateFeedback(CMD_TYPE_LED, currentLEDState, 0);
    sendStateFeedback(CMD_TYPE_BLINDS, currentBlindsState, 0);
    sendStateFeedback(CMD_TYPE_HIFI, (uint8_t)currentHiFiRelayState, 0);
    sendStateFeedback(CMD_TYPE_DOOR, currentDoorState, 0);
    readDHTAndSendReport(); // Initial DHT read

    // Test LED output (on/off only)
    Serial.println("Testing LED output...");
    setLED(true);
    delay(1000);
    setLED(false);
    delay(1000);
    setLED(true);
    delay(1000);
    setLED(false);
    Serial.println("LED test complete");
}

void loop() {
    // Motor safety timeout
    if (currentBlindsState != 0 && !motorStoppedByTimeout) {
        if (millis() - blindsMotorStartTime > BLINDS_MAX_RUN_TIME_MS) {
            Serial.println("BLINDS: Safety timeout! Stopping motor.");
            controlBlindsMotor(0);
            motorStoppedByTimeout = true;
            sendStateFeedback(CMD_TYPE_BLINDS, currentBlindsState, 0);
        }
    }

    // Periodic DHT reading
    if (millis() - lastDHTReadTime > DHT_READ_INTERVAL_MS) {
        readDHTAndSendReport();
        lastDHTReadTime = millis();
    }

    // Continuous door monitoring
    checkReedSwitchAndSendState();

    delay(10); // Small delay to yield to other tasks
}
