# 🏠 Smart Home & IoT Projects

This repository is a collection of my personal and professional IoT projects focused on **home automation, energy efficiency, and embedded systems**.

## 📡 Projects

| Project                                                              | Description                                                                                                                                                                                                                                           | Technologies                                                                             |
| -------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------- |
| [Ethernet ↔ ESP-NOW Gateway](./ethernet-espnow-gateway)              | Bridges ESP-NOW devices with Home Assistant via MQTT, enabling blinds control, LED dimming, door sensors, and temperature/humidity reporting.                                                                                                         | ESP32, Ethernet (DM9051), MQTT, Home Assistant Discovery, ESP-NOW                        |
| [ESP32 Blinds & Sensor Controller](./esp32-blinds-sensor-controller) | Controls blinds via MOSFETs with safety timeouts, manages simple LED and HiFi relay states, reads DHT22 temperature/humidity sensor, and monitors door state via a reed switch. Integrates with a gateway using ESP-NOW with encrypted communication. | ESP32, ESP-NOW, DHT22, MOSFET motor control, Reed switch, MQTT/Home Assistant compatible |                              |
| [ESP32 Blinds & Sensor Controller](./esp32-blinds-sensor-controller) | (https://www.google.com/search?q=https://github.com/D20N1/ESP-NOW-Battery-Powered-Remote-Controller) | An ultra-low-power, battery-operated remote control that uses ESP-NOW to send commands to the gateway. It spends most of its time in deep sleep to maximize battery life.	 | ESP32, ESP-NOW, DHT22, MOSFET motor control, Reed switch, MQTT/Home Assistant compatible |

## 🎯 Purpose

These projects demonstrate:
- **Embedded development** with ESP32 (ESP-NOW, Ethernet, WiFi)
- **MQTT integration** and Home Assistant discovery
- **Smart lighting and blind control**
