#include "potentiometer.h"
#include <stdio.h>

static uint adc_channel = 0;

// Deadzone in the center (45-55% = center/off position)
#define CENTER_MIN 45.0f
#define CENTER_MAX 55.0f

void potentiometer_init(uint pin) {
    printf("[POTENTIOMETER] Initializing on GPIO %d\n", pin);
    
    // Initialize ADC hardware (safe to call multiple times)
    adc_init();
    
    // Initialize the GPIO for ADC use
    adc_gpio_init(pin);
    printf("[POTENTIOMETER] GPIO %d configured for ADC\n", pin);
    
    // Determine ADC channel from GPIO pin
    if (pin >= 26 && pin <= 29) {
        adc_channel = pin - 26;
        printf("[POTENTIOMETER] Using ADC channel %d\n", adc_channel);
    } else {
        printf("[ERROR] Invalid ADC pin %d (must be 26-29)\n", pin);
    }
}

potentiometer_reading_t potentiometer_read(void) {
    potentiometer_reading_t reading;
    
    // Select the ADC input channel
    adc_select_input(adc_channel);
    
    // Read the ADC value (12-bit: 0-4095)
    reading.raw_adc = adc_read();
    
    // Convert to voltage (0-3.3V)
    reading.voltage = reading.raw_adc * 3.3f / 4095.0f;
    
    // Convert to percentage (0-100%)
    reading.percentage = (reading.voltage / 3.3f) * 100.0f;
    
    // Determine direction based on position
    if (reading.percentage < CENTER_MIN) {
        reading.direction = -1;  // Counter-clockwise (Pump 2)
    } else if (reading.percentage > CENTER_MAX) {
        reading.direction = 1;   // Clockwise (Pump 1)
    } else {
        reading.direction = 0;   // Center (Off)
    }
    
    return reading;
}