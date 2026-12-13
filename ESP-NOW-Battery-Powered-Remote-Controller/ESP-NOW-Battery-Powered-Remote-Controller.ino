#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include "secrets.h" // Include the secrets file

// Command types (must match your gateway code)
#define CMD_TYPE_LED 0
#define CMD_TYPE_BLINDS 1
#define CMD_TYPE_HIFI 2
#define CMD_TYPE_HA_ACTION 5 // Custom type for Home Assistant actions

// GPIO pin numbers for each button
#define BUTTON_1_PIN 32  // Blinds down
#define BUTTON_2_PIN 27  // Blinds stop
#define BUTTON_3_PIN 25  // Blinds up
#define BUTTON_4_PIN 4   // LED decrease
#define BUTTON_5_PIN 15  // LED increase
#define BUTTON_6_PIN 2   // All lights off

// ESP-NOW Data Structure (matches your gateway code)
typedef struct {
    uint8_t messageType;
    uint8_t commandType;
    uint8_t targetID;
    uint8_t value;
    uint8_t subCommand;
    uint8_t sequenceNum;
} EspNowCommand;

// Global Variables
EspNowCommand remoteCommand;

// Simple callback function
void OnDataSent() {
  Serial.println("Data sent callback triggered");
}

void setup() {
    Serial.begin(115200);
    Serial.println("LOLIN32 Remote Woke Up");

    // Set all button pins as INPUT_PULLDOWN to ensure stable state
    // Now configured for active-high buttons connected to 3.3V
    pinMode(BUTTON_1_PIN, INPUT_PULLDOWN);
    pinMode(BUTTON_2_PIN, INPUT_PULLDOWN);
    pinMode(BUTTON_3_PIN, INPUT_PULLDOWN);
    pinMode(BUTTON_4_PIN, INPUT_PULLDOWN);
    pinMode(BUTTON_5_PIN, INPUT_PULLDOWN);
    pinMode(BUTTON_6_PIN, INPUT_PULLDOWN);

    // Set WiFi to station mode
    WiFi.mode(WIFI_STA);

    // Initialize ESP-NOW
    if (esp_now_init() != ESP_OK) {
        Serial.println("Error initializing ESP-NOW");
        goToSleep(); // Go back to sleep if initialization fails
        return;
    }

    // Register a simple send callback
    esp_now_register_send_cb((esp_now_send_cb_t)OnDataSent);

    // Register peer (the gateway)
    esp_now_peer_info_t peerInfo;
    memset(&peerInfo, 0, sizeof(peerInfo));
    // Now using the address from secrets.h
    memcpy(peerInfo.peer_addr, gatewayAddress, 6);
    peerInfo.channel = 1; // Use channel 1 for ESP-NOW
    peerInfo.encrypt = true;
    // Now using the encryption key from secrets.h
    memcpy(peerInfo.lmk, ENCRYPTION_KEY, 16);
    
    // Add peer
    if (esp_now_add_peer(&peerInfo) != ESP_OK){
        Serial.println("Failed to add peer");
        goToSleep(); // Go back to sleep if adding peer fails
        return;
    }

    // Determine which button woke up the device
    esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();
    
    // We will now always perform a manual digitalRead check,
    // as the hardware wakeup status has proven to be unreliable.
    
    uint64_t new_wakeup_pin_mask = 0;
    // Check for HIGH signal, matching the new wiring and pull-down resistor
    if (digitalRead(BUTTON_1_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_1_PIN);
    }
    if (digitalRead(BUTTON_2_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_2_PIN);
    }
    if (digitalRead(BUTTON_3_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_3_PIN);
    }
    if (digitalRead(BUTTON_4_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_4_PIN);
    }
    if (digitalRead(BUTTON_5_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_5_PIN);
    }
    if (digitalRead(BUTTON_6_PIN) == HIGH) {
        new_wakeup_pin_mask |= (1ULL << BUTTON_6_PIN);
    }
    Serial.printf("New wakeup pin mask from digitalRead: 0x%llX\n\n", new_wakeup_pin_mask);
    
    // Initialize the command structure
    remoteCommand.messageType = 0; // Command message type
    remoteCommand.targetID = 1;    // Target the controller (ID 1)
    remoteCommand.subCommand = 0;  // No subcommand
    remoteCommand.sequenceNum = 0; // No sequence number
    
    // Use the new pin mask to check which button woke up the device
    if (new_wakeup_pin_mask & (1ULL << BUTTON_1_PIN)) {
        Serial.println("Button 1 pressed - Blinds Down");
        remoteCommand.commandType = CMD_TYPE_BLINDS;
        remoteCommand.value = 2; // Blinds Down
    } else if (new_wakeup_pin_mask & (1ULL << BUTTON_2_PIN)) {
        Serial.println("Button 2 pressed - Blinds Stop");
        remoteCommand.commandType = CMD_TYPE_BLINDS;
        remoteCommand.value = 0; // Blinds Stop
    } else if (new_wakeup_pin_mask & (1ULL << BUTTON_3_PIN)) {
        Serial.println("Button 3 pressed - Blinds Up");
        remoteCommand.commandType = CMD_TYPE_BLINDS;
        remoteCommand.value = 1; // Blinds Up
    } else if (new_wakeup_pin_mask & (1ULL << BUTTON_4_PIN)) {
        Serial.println("Button 4 pressed - LED Decrease");
        remoteCommand.commandType = CMD_TYPE_LED;
        remoteCommand.value = 10; // Decrease by 10%
    } else if (new_wakeup_pin_mask & (1ULL << BUTTON_5_PIN)) {
        Serial.println("Button 5 pressed - LED Increase");
        remoteCommand.commandType = CMD_TYPE_LED;
        remoteCommand.value = 20; // Increase by 20%
    } else if (new_wakeup_pin_mask & (1ULL << BUTTON_6_PIN)) {
        Serial.println("Button 6 pressed - All Lights Off");
        remoteCommand.commandType = CMD_TYPE_HA_ACTION;
        remoteCommand.value = 1; // Custom value for all lights off
    } else {
        Serial.println("No button pressed or unstable state");
        goToSleep(); // Go back to sleep if no button is pressed
        return;
    }

    // Send the command
    esp_err_t result = esp_now_send(gatewayAddress, (uint8_t *) &remoteCommand, sizeof(remoteCommand));
    if (result == ESP_OK) {
        Serial.println("Sent with success");
    } else {
        Serial.println("Error sending the data");
    }
    
    // Go to sleep now
    goToSleep();
}

void loop() {
    // Empty - device spends most time in deep sleep
}

void goToSleep() {
    Serial.println("Going to sleep now");
    
    // Use the correct constant to enable wakeup on any of the specified pins.
    // Now configured for active-high buttons
    esp_sleep_enable_ext1_wakeup(
        (1ULL << BUTTON_1_PIN) | 
        (1ULL << BUTTON_2_PIN) | 
        (1ULL << BUTTON_3_PIN) |
        (1ULL << BUTTON_4_PIN) |
        (1ULL << BUTTON_5_PIN) |
        (1ULL << BUTTON_6_PIN), 
        ESP_EXT1_WAKEUP_ANY_HIGH
    );
    
    // Small delay to allow serial print to finish
    delay(200);
    esp_deep_sleep_start();
}
