#ifndef UV_LED_H
#define UV_LED_H

#include "pico/stdlib.h"
#include <stdbool.h>

// UV LED pin definition
#define UV_LED_PIN 15  // GPIO pin for UV LED control

// UV LED state
typedef enum {
    UV_LED_OFF = 0,
    UV_LED_ON = 1
} uv_led_state_t;

// Initialization
void uv_led_init(void);

// Control functions
void uv_led_on(void);
void uv_led_off(void);
void uv_led_toggle(void);
void uv_led_set(bool state);

// Utility functions
uv_led_state_t uv_led_get_state(void);
void uv_led_blink(uint32_t duration_ms, uint8_t count);
void uv_led_pulse(uint32_t duration_ms);

// Reward activation - turns on UV LED to reveal hidden text
void uv_led_reveal_reward(void);

#endif // UV_LED_H