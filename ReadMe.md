# System Setup and Project Overview

## Overview
This project is a **Raspberry Pi Pico (RP2040)–based embedded system** that integrates RFID authentication, water pump control, sensing modules, LCD display, and a USB camera with OCR support. The system is designed to control water pumps based on user interaction, sensor readings, and authenticated access.

The implementation includes **low-level C drivers** for hardware control and a **Python OCR module** for camera-based text recognition.

---

## Hardware Components and Cost Breakdown

### Table 8: Component Cost Breakdown

| Component | Part Number / Description | Qty |
|---------|---------------------------|-----|-----------------|
| Raspberry Pi Pico | RP2040 | 1 
| RFID Module | MFRC522 | 1 
| LCD Display | 20x4 with I2C | 1 
| Motor Driver | L298N (ST L298N) | 1 
| Water Pumps | 12V DC | 2 
| Water Level Sensor | – | 1 
| Potentiometer | 10kΩ | 1 
| Push Buttons | – | 2 
| UV LED | 395nm | 1 
| USB Camera Module | – | 1 
| Miscellaneous | Wires, resistors, connectors | –


---

## Software Architecture

The software is divided into **modular C drivers** running on the Raspberry Pi Pico and a **Python-based OCR module** running on a host machine.

### Main Responsibilities
- **RFID Authentication:** MFRC522-based access control
- **Pump Control:** Speed and direction control via L298N
- **User Interface:** 20x4 I2C LCD and push buttons
- **Sensing:** Water level and potentiometer input
- **Camera & OCR:** USB camera with Python OCR processing

---

## Source Code Statistics

### Table 9: Lines of Code (LOC) Analysis

| File | LOC | Comments | Blank Lines |
|-----|-----|----------|-------------|
| main.c | 470 | 85 | 60 |
| rfid_driver.c | 245 | 40 | 35 |
| rfid_driver.h | 75 | 30 | 10 |
| pump_driver.c | 120 | 25 | 20 |
| pump_driver.h | 60 | 20 | 10 |
| lcd_driver.c | 180 | 30 | 25 |
| lcd_driver.h | 70 | 25 | 10 |
| water_sensor.c | 50 | 15 | 10 |
| water_sensor.h | 30 | 10 | 5 |
| potentiometer.c | 45 | 12 | 8 |
| potentiometer.h | 25 | 8 | 5 |
| **Total** | **1370** | **300** | **198** |

---

## Setup Instructions

### 1. Hardware Setup
1. Connect the **Raspberry Pi Pico** to your development machine via USB.
2. Wire the components according to their respective interfaces:
   - RFID → SPI
   - LCD → I2C
   - Water Pumps → L298N Motor Driver
   - Water Sensor → GPIO / ADC
   - Potentiometer → ADC
   - Push Buttons → GPIO
   - UV LED → GPIO with current-limiting resistor
3. Ensure a **separate 12V power supply** is used for the water pumps.

---

### 2. Firmware Compilation and Upload
1. Build the Pico firmware using the Pico SDK.
2. Flash the generated `.uf2` file to the Raspberry Pi Pico.
3. Verify LCD output and serial debug messages.

---

### 3. Python OCR Integration

The OCR functionality is implemented in:
```
integrated_ocr.py
```

#### Steps:
1. Connect the **USB Camera Module** to your PC.
2. Open `integrated_ocr.py` using Python 3.
3. When prompted, **select `COM3`** as the serial port.
4. Run the script:
```
python integrated_ocr.py
```
5. The script will capture frames, perform OCR, and communicate results via serial.

> Selecting **COM3** is sufficient for normal operation.

---

## Notes
- Ensure correct baud rate matching between the Pico firmware and Python script.
- Pump power lines must **not** be driven directly from the Pico.
- OCR accuracy depends on lighting and camera focus.

---

## License
This project is intended for **academic and educational use**.

