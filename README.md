# 🏠 Smart Home & IoT Projects

Ovaj repozitorijum sadrži moje lične i profesionalne IoT projekte fokusirane na **automatizaciju doma, energetsku efikasnost i ugrađene sisteme**.

## 📡 Projects

| Project                                                              | Description                                                                                                                                                                                                                                           | Technologies                                                                             |
| -------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------- |
| [Ethernet ↔ ESP-NOW Gateway](./ethernet-espnow-gateway)              | Bridges ESP-NOW devices with Home Assistant via MQTT, enabling blinds control, LED dimming, door sensors, and temperature/humidity reporting.                                                                                                         | ESP32, Ethernet (DM9051), MQTT, Home Assistant Discovery, ESP-NOW                        |
| [ESP32 Blinds & Sensor Controller](./esp32-blinds-sensor-controller) | Controls blinds via MOSFETs with safety timeouts, manages simple LED and HiFi relay states, reads DHT22 temperature/humidity sensor, and monitors door state via a reed switch. Integrates with a gateway using ESP-NOW with encrypted communication. | ESP32, ESP-NOW, DHT22, MOSFET motor control, Reed switch, MQTT/Home Assistant compatible |                              |

## 🎯 Purpose

Ovi projekti demonstriraju:

* **Embedded development** sa ESP32 (ESP-NOW, Ethernet, WiFi)
* **MQTT integraciju** i Home Assistant Discovery
* **Kontrolu svetla i zavesa**, senzorsku automatizaciju i nadzor uređaja
* **Sigurnosne mehanizme**, debounce logiku i zaštitu motora/zavesa
