# ppe-microclimate-iot

An IoT and wearable robotics prototype designed to reduce heat stress, sweat buildup, and humidity discomfort inside full-cover Personal Protective Equipment (PPE) or surgical gowns used by healthcare workers.

It uses an **ESP32-C3 SuperMini**, **GY-BME280** microclimate sensing, dual isolated power rails (no-solder build), HEPA/N95-filtered positive-pressure airflow via a **5015 12V blower fan**, an optoisolated **LR7843 MOSFET** PWM driver, and haptic heat-stress alerts.

> **Medical & Biosafety Disclaimer:** This project is an academic/engineering **research prototype** only. It is **not** a certified medical device. Before any clinical or surgical use, proper biosafety validation, HEPA filtration efficiency testing, electrical isolation checks, and sterilization protocols are mandatory.

---

## Key Features

- **Positive-Pressure Micro-Ventilation:** A 12V 5015 brushless blower draws ambient air through HEPA/N95 filter media into the PPE suit, reducing humidity while keeping unfiltered outside air from entering.
- **No Auto-Shutdown Power Design:** Uses a dedicated **1.5A Mini Boost (5V)** for the ESP32-C3 SuperMini and sensors, eliminating the low-current cutoff issue common in power bank modules (e.g., IP5306).
- **Isolated 12V Fan Rail:** A separate **MT3608** boost converter feeds only the 12V blower fan, protecting the 3.3V microcontroller from low-battery boost voltage spikes.
- **Optoisolated PWM Speed Control:** Uses an **LR7843 MOSFET Switch Control Module** (3.3V logic compatible) to safely drive the blower fan based on real-time temperature and humidity hysteresis.
- **Silent Haptic Alerts:** A shaftless coin vibration motor alerts the wearer discreetly during prolonged heat stress or high humidity.
- **No-Solder Modular Build:** Designed using mini breadboards, screw terminal blocks, and Dupont jumper wires for rapid prototyping and easy component replacement.

---

## System Architecture

```text
[2x 18650 Li-ion (Parallel: 3.7V, 4000mAh)] <--- [TP4056 (DW01A Protection)]
          │
          ├──► [Switch 1] ──► [1.5A Mini Boost (5.0V)] ──► [ESP32-C3 SuperMini]
          │                                                       ├──► [GY-BME280 (I2C: Temp, RH%, Pressure)]
          │                                                       ├──► [Coin Vibration Motor (Haptic Alert)]
          │                                                       └──► [PWM Signal (3.3V)]
          │                                                                     │
          └──► [Switch 2] ──► [MT3608 Boost (12.0V)] ──► [LR7843 MOSFET Module] ◄┘
                                                                 │
                                                                 ▼
                                                     [5015 12V Blower Fan]
                                                                 │
                                                      [HEPA / N95 Filter]
                                                                 ▼
                                                 [Silicone Tube → Inside PPE]
                                                                 │
                                                   [One-Way Exhaust Check Valve]
```
