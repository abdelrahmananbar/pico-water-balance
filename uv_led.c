#include "uv_led.h"
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include <stdio.h>

// Current UV LED state
static uv_led_state_t current_state = UV_LED_OFF;

void uv_led_init(void) {
    // Initialize GPIO pin for UV LED
    gpio_init(UV_LED_PIN);
    gpio_set_dir(UV_LED_PIN, GPIO_OUT);
    
    // IMPORTANT: Ensure LED starts OFF
    gpio_put(UV_LED_PIN, 0);
    sleep_ms(10);  // Small delay to ensure pin settles
    gpio_put(UV_LED_PIN, 0);  // Write again to be sure
    
    current_state = UV_LED_OFF;
    printf("[UV_LED] Initialized on GP%d - LED should be OFF\n", UV_LED_PIN);
}

void uv_led_on(void) {
    gpio_put(UV_LED_PIN, 1);
    current_state = UV_LED_ON;
    printf("[UV_LED] Turned ON\n");
}

void uv_led_off(void) {
    gpio_put(UV_LED_PIN, 0);
    current_state = UV_LED_OFF;
    printf("[UV_LED] Turned OFF\n");
}

void uv_led_toggle(void) {
    if (current_state == UV_LED_ON) {
        uv_led_off();
    } else {
        uv_led_on();
    }
}

void uv_led_set(bool state) {
    if (state) {
        uv_led_on();
    } else {
        uv_led_off();
    }
}

uv_led_state_t uv_led_get_state(void) {
    return current_state;
}

void uv_led_blink(uint32_t duration_ms, uint8_t count) {
    printf("[UV_LED] Blinking %d times (%lu ms each)\n", count, duration_ms);
    
    for (uint8_t i = 0; i < count; i++) {
        uv_led_on();
        sleep_ms(duration_ms);
        uv_led_off();
        
        if (i < count - 1) {
            sleep_ms(duration_ms);
        }
    }
}

void uv_led_pulse(uint32_t duration_ms) {
    printf("[UV_LED] Pulsing for %lu ms\n", duration_ms);
    uv_led_on();
    sleep_ms(duration_ms);
    uv_led_off();
}

void uv_led_reveal_reward(void) {
    printf("[UV_LED] *** REVEALING HIDDEN REWARD TEXT ***\n");
    uv_led_on();
}