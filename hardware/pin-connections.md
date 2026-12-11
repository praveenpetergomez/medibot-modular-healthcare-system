# Medibot – Hardware Pin Connections

This document describes the hardware connections used in the two separately developed Medibot modules.

- Medication Management & Automated Dispensing
- MAX30102 Health Monitoring

**Main Controller:** ESP32 DevKit V1

---

## 1. Medication Management & Automated Dispensing

### 1.1 I2C Connections

| Component | Pin | ESP32 Connection |
|---|---|---|
| DS3231 RTC | SDA | GPIO 21 |
| DS3231 RTC | SCL | GPIO 22 |
| PCA9685 | SDA | GPIO 21 |
| PCA9685 | SCL | GPIO 22 |

Both devices share the ESP32 I2C bus.

### 1.2 SPI Connections

The RC522 RFID reader and SPI OLED share the ESP32 SPI bus.

| ESP32 SPI Signal | ESP32 GPIO |
|---|---|
| SCK | GPIO 18 |
| MISO | GPIO 19 |
| MOSI | GPIO 23 |

**RC522 RFID Reader**

| RC522 Pin | ESP32 Connection |
|---|---|
| SCK | GPIO 18 |
| MISO | GPIO 19 |
| MOSI | GPIO 23 |
| SDA / SS | GPIO 5 |
| RST | GPIO 14 |

**OLED Display (SPI)**

| OLED Pin | ESP32 Connection |
|---|---|
| CLK / SCK | GPIO 18 |
| DIN / MOSI | GPIO 23 |
| DC | GPIO 26 |
| CS | GPIO 27 |
| RESET | GPIO 25 |

Note: The OLED pin labelled SDA or DIN on some modules is used as SPI MOSI in this configuration, not I2C SDA.

### 1.3 GPIO Connections

| Component | Signal | ESP32 GPIO |
|---|---|---|
| Buzzer | Signal | GPIO 4 |
| KY-011 LED | Red | GPIO 32 |
| KY-011 LED | Green | GPIO 33 |
| Pushbutton | Signal | GPIO 13 |

The pushbutton is configured using `INPUT_PULLUP`. Connect the button between GPIO 13 and GND.

### 1.4 PCA9685 Servo Connections

| PCA9685 Channel | Servo | Function |
|---|---|---|
| CH0 | SG90 | Cartridge T1 gate |
| CH1 | SG90 | Cartridge T2 gate |
| CH2 | SG90 | Cartridge T3 gate |
| CH3 | MG90S | Final dispensing mechanism |

Servo control is handled through the PCA9685 using a 50 Hz PWM frequency.

### 1.5 Power Connections

| Component / Connection | Power |
|---|---|
| ESP32 DevKit V1 | USB power |
| PCA9685 logic VCC | 3.3V |
| PCA9685 servo V+ | External regulated 5V supply |
| SG90 and MG90S servos | External 5V servo supply |
| System ground | Common GND |

The external servo power supply ground must be connected to the ESP32 and PCA9685 ground.

Do not power the servo motors from the ESP32 3.3V output.

Check the power requirements of individual breakout boards before connecting their supply pins.

---

## 2. MAX30102 Health Monitoring

### 2.1 I2C Connections

| MAX30102 Pin | ESP32 Connection |
|---|---|
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| VIN | 3.3V* |
| GND | GND |

*Verify the supply-voltage requirements of the specific MAX30102 breakout board.

### 2.2 Wireless Communication

The ESP32 uses its built-in Wi-Fi connectivity to transmit sensor readings to the Blynk IoT cloud platform.

| Component | Communication |
|---|---|
| ESP32 | Wi-Fi |
| Blynk Cloud | Internet |
| Web Dashboard | Remote monitoring |
| Mobile Dashboard | Remote monitoring |

**Blynk Virtual Datastreams**

| Virtual Pin | Parameter |
|---|---|
| V0 | Heart Rate (BPM) |
| V1 | IR Sensor Reading |
| V2 | Sensor Status |

---

## 3. Communication Interfaces Summary

| Interface | Connected Components |
|---|---|
| I2C | DS3231, PCA9685, MAX30102 |
| SPI | RC522, OLED |
| GPIO | Buzzer, KY-011 LED, Pushbutton |
| PWM (PCA9685) | Three SG90 servos and one MG90S servo |
| Wi-Fi | ESP32 to Blynk Cloud |

**Development Note:** Medication dispensing and health monitoring currently use separate firmware programs. Their combined firmware integration is planned for a future development stage.
