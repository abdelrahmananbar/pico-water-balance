#ifndef POTENTIOMETER_DRIVER_H
#define POTENTIOMETER_DRIVER_H

#include "pico/stdlib.h"
#include "hardware/adc.h"

typedef struct {
    uint16_t raw_adc;      // Raw ADC value (0-4095)
    float voltage;         // Voltage (0-3.3V)
    float percentage;      // Position percentage (0-100%)
    int8_t direction;      // -1 = CCW (left), 0 = center, +1 = CW (right)
} potentiometer_reading_t;

/**
 * Initialize the potentiometer
 * @param pin GPIO pin connected to potentiometer (26-29 for ADC)
 */
void potentiometer_init(uint pin);

/**
 * Read potentiometer position and determine direction
 * @return potentiometer_reading_t with position and direction
 */
potentiometer_reading_t potentiometer_read(void);

#endif // POTENTIOMETER_DRIVER_H