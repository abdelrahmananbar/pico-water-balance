#ifndef WATER_SENSOR_H
#define WATER_SENSOR_H

#include "pico/stdlib.h"
#include "hardware/adc.h"

// Water sensor reading structure
typedef struct {
    uint16_t raw_adc;      // Raw ADC value (0-4095)
    float voltage;         // Voltage (0-3.3V)
    float percentage;      // Water level percentage (0-100%)
} water_sensor_reading_t;

// Initialize water sensor on specified GPIO pin
// pin must be ADC capable: GPIO 26, 27, 28, or 29
void water_sensor_init(uint pin);

// Read current water sensor values
water_sensor_reading_t water_sensor_read(void);

#endif // WATER_SENSOR_H