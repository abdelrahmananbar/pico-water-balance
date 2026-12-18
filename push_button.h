#ifndef PUSH_BUTTON_H
#define PUSH_BUTTON_H

#include "pico/stdlib.h"

// Button pin - GP15 (you can change this)
#define BUTTON_PIN 21

// Initialize the USB button
void usb_button_init(void);

// Check if button is pressed (returns true if pressed)
bool usb_button_is_pressed(void);

// Wait for button press
void usb_button_wait_for_press(void);

#endif // USB_BUTTON_H