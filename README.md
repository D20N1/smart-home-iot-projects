# Smart Home IoT Projects

ESP32-based home automation system: battery-powered remotes and room controllers talk to a central gateway over encrypted ESP-NOW, and the gateway connects everything to Home Assistant over MQTT.

Written in C++ with the Arduino framework for ESP32.

## Architecture

```
 Battery remote (deep sleep)              Room controller
 6 buttons, wakes on press                blinds motors, LED, HiFi relay,
          │                               DHT22, balcony door reed switch
          │ ESP-NOW (encrypted)                    │ ESP-NOW (encrypted)
          └──────────────┐          ┌──────────────┘
                         ▼          ▼
                 Ethernet ↔ ESP-NOW gateway
                         │ Ethernet, MQTT
                         ▼
                  Home Assistant (MQTT discovery)
```

## Projects

### [Ethernet ↔ ESP-NOW Gateway](./ethernet-espnow-gateway)
Central bridge between the ESP-NOW devices and Home Assistant.
- Wired Ethernet (DM9051 over SPI) to the MQTT broker, so the ESP-NOW radio is free for the devices.
- Registers its entities with **Home Assistant MQTT discovery**: blinds, LED light, HiFi switch, balcony door sensor, temperature and humidity.
- Turns HA commands into ESP-NOW messages and publishes state feedback back to HA.
- Forwards button presses from the battery remote to other devices over MQTT.

**Tech:** ESP32, DM9051 Ethernet, ESP-NOW, MQTT (PubSubClient), ArduinoJson

### [ESP32 Blinds & Sensor Controller](./esp32-blinds-sensor-controller)
Room controller that sits next to the blinds motor.
- Drives the blinds motor up/down through MOSFETs, with a **60 s maximum run time** and a short cooldown between commands to protect the motor.
- Switches an LED strip and a HiFi power relay.
- Reports temperature and humidity (DHT22) every 15 minutes.
- Monitors the balcony door with a debounced reed switch.
- Sends state feedback to the gateway after every command.

**Tech:** ESP32, ESP-NOW, DHT22, MOSFET switching, reed switch

### [ESP-NOW Battery-Powered Remote Controller](./ESP-NOW-Battery-Powered-Remote-Controller)
Six-button remote that sleeps almost all the time.
- Stays in **deep sleep** and wakes on any button press (EXT1 wakeup).
- Reads which button was pressed, sends one ESP-NOW command and goes straight back to sleep.
- Buttons: blinds up / stop / down, LED brighter / dimmer, all lights off.

**Tech:** ESP32 (LOLIN32), ESP-NOW, deep sleep

## Setup

Each project keeps its credentials, keys and MAC addresses in a `secrets.h` file that is **not** in this repository.

1. Open the project folder in Arduino IDE (ESP32 board package installed).
2. Copy `secrets.h.example` to `secrets.h` in the same folder and fill in your own values.
3. All devices must use the same 16-byte ESP-NOW encryption key.
4. Build and flash.

Required libraries: `PubSubClient`, `ArduinoJson` (gateway), `DHT sensor library` (room controller).

## License

MIT
