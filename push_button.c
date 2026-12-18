#include "push_button.h"

void usb_button_init(void) {
    // Initialize the button pin as input with pull-up
    gpio_init(BUTTON_PIN);
    gpio_set_dir(BUTTON_PIN, GPIO_IN);
    gpio_pull_up(BUTTON_PIN);
}

bool usb_button_is_pressed(void) {
    // Button is pressed when pin reads LOW (pulled to ground)
    return !gpio_get(BUTTON_PIN);
}

void usb_button_wait_for_press(void) {
    // Wait until button is pressed
    while (!usb_button_is_pressed()) {
        sleep_ms(10);
    }
    
    // Debounce delay
    sleep_ms(50);
    
    // Wait until button is released
    while (usb_button_is_pressed()) {
        sleep_ms(10);
    }
    
    // Debounce delay
    sleep_ms(50);
}