# Decorative-LED-Lighting-System-For-HAMK-Valkeakoski-Building-Windows
A Smart Distributed Control System Using  ESP32 Microcontrollers and Raspberry Pi
A distributed IoT lighting control system built for the 18-window façade of Building B at HAMK University of Applied Sciences, Valkeakoski, Finland.
Each window is fitted with a 12 V WS2815 addressable LED strip controlled by an ESP32-C3 SuperMini microcontroller. All 18 units communicate wirelessly over MQTT and are managed through a Node-RED web dashboard running on a Raspberry Pi 3. The system supports 21 lighting patterns, real-time status monitoring, temperature sensing, and over-the-air firmware updates.
What's in this repository

ESP32_MQTT_2_0.ino — Arduino firmware for the ESP32-C3 units
flows_2_0.json — Node-RED dashboard and MQTT control flows
README.md — Full setup and deployment guide

Tech stack
ESP32-C3 WS2815 LEDs MQTT Mosquitto Node-RED Raspberry Pi 3 Arduino ArduinoOTA
Key features

Control all 18 windows simultaneously with a single MQTT command
21 built-in lighting patterns with smooth cross-fade transitions
Real-time temperature monitoring and automatic overheat protection
Automatic state restoration after power loss or network interruption
Wireless OTA firmware updates — no USB cable needed after first flash
Runs entirely on the local network — no cloud dependency

Built by
Raveendra Thudugala — Bachelor's Thesis, HAMK University of Applied Sciences, 2026
