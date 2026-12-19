#include <stdio.h>
#include <stdarg.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
/* main.c declares the functions it uses; these are the ones this file calls before defining them. */
void lcd_clear(void);
void lcd_write_char(char c);
void lcd_write_string(const char *str);
void lcd_write_line(uint8_t line, const char *str);

/* 20x4 HD44780 LCD behind a PCF8574 I2C backpack, on i2c0 (GP0 SDA, GP1 SCL). */
#define LCD_ADDR 0x27

// LCD commands
#define LCD_CLEARDISPLAY 0x01
#define LCD_RETURNHOME 0x02
#define LCD_ENTRYMODESET 0x04
#define LCD_DISPLAYCONTROL 0x08
#define LCD_CURSORSHIFT 0x10
#define LCD_FUNCTIONSET 0x20
#define LCD_SETCGRAMADDR 0x40
#define LCD_SETDDRAMADDR 0x80

// Flags for display entry mode
#define LCD_ENTRYRIGHT 0x00
#define LCD_ENTRYLEFT 0x02
#define LCD_ENTRYSHIFTINCREMENT 0x01
#define LCD_ENTRYSHIFTDECREMENT 0x00

// Flags for display on/off control
#define LCD_DISPLAYON 0x04
#define LCD_DISPLAYOFF 0x00
#define LCD_CURSORON 0x02
#define LCD_CURSOROFF 0x00
#define LCD_BLINKON 0x01
#define LCD_BLINKOFF 0x00

// Flags for function set
#define LCD_8BITMODE 0x10
#define LCD_4BITMODE 0x00
#define LCD_2LINE 0x08
#define LCD_1LINE 0x00
#define LCD_5x10DOTS 0x04
#define LCD_5x8DOTS 0x00

// Backlight control
#define LCD_BACKLIGHT 0x08
#define LCD_NOBACKLIGHT 0x00

// Enable bit
#define ENABLE 0x04

#define LCD_CHARACTER 1
#define LCD_COMMAND 0

static uint8_t lcd_backlight_state = LCD_BACKLIGHT;

// Private functions
static void lcd_toggle_enable(uint8_t val) {
    sleep_us(500);
    i2c_write_blocking(i2c_default, LCD_ADDR, &val, 1, false);
    sleep_us(500);
    val |= ENABLE;
    i2c_write_blocking(i2c_default, LCD_ADDR, &val, 1, false);
    sleep_us(500);
    val &= ~ENABLE;
    i2c_write_blocking(i2c_default, LCD_ADDR, &val, 1, false);
    sleep_us(500);
}

static void lcd_send_byte(uint8_t val, uint8_t mode) {
    uint8_t high = mode | (val & 0xF0) | lcd_backlight_state;
    uint8_t low = mode | ((val << 4) & 0xF0) | lcd_backlight_state;

    i2c_write_blocking(i2c_default, LCD_ADDR, &high, 1, false);
    lcd_toggle_enable(high);
    i2c_write_blocking(i2c_default, LCD_ADDR, &low, 1, false);
    lcd_toggle_enable(low);
}

void lcd_init(void) {
    // Wait for LCD to power up
    sleep_ms(50);

    // Initialization sequence for 4-bit mode
    uint8_t init_sequence[] = {0x03, 0x03, 0x03, 0x02};
    for (int i = 0; i < 4; i++) {
        uint8_t cmd = init_sequence[i] << 4 | lcd_backlight_state;
        i2c_write_blocking(i2c_default, LCD_ADDR, &cmd, 1, false);
        lcd_toggle_enable(cmd);
        sleep_ms(5);
    }

    // Initialize display
    lcd_send_byte(LCD_FUNCTIONSET | LCD_2LINE | LCD_5x8DOTS | LCD_4BITMODE, LCD_COMMAND);
    lcd_send_byte(LCD_DISPLAYCONTROL | LCD_DISPLAYON | LCD_CURSOROFF | LCD_BLINKOFF, LCD_COMMAND);
    lcd_clear();
    lcd_send_byte(LCD_ENTRYMODESET | LCD_ENTRYLEFT, LCD_COMMAND);
    
    sleep_ms(100);
}

void lcd_clear(void) {
    lcd_send_byte(LCD_CLEARDISPLAY, LCD_COMMAND);
    sleep_ms(2);
}

void lcd_set_cursor(uint8_t line, uint8_t position) {
    uint8_t line_offsets[] = {0x00, 0x40, 0x14, 0x54};
    if (line < 4) {
        lcd_send_byte(LCD_SETDDRAMADDR | (position + line_offsets[line]), LCD_COMMAND);
    }
}

void lcd_write_char(char c) {
    lcd_send_byte(c, LCD_CHARACTER);
}

void lcd_write_string(const char *str) {
    while (*str) {
        lcd_write_char(*str++);
    }
}

void lcd_write_line(uint8_t line, const char *str) {
    lcd_set_cursor(line, 0);
    lcd_write_string(str);
    
    // Clear the rest of the line
    uint8_t len = 0;
    const char *temp = str;
    while (*temp++ && len < 20) len++;
    
    for (uint8_t i = len; i < 20; i++) {
        lcd_write_char(' ');
    }
}

void lcd_printf(uint8_t line, const char *format, ...) {
    char buffer[21]; // 20 chars + null terminator
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    
    lcd_write_line(line, buffer);
}

void lcd_backlight_on(void) {
    lcd_backlight_state = LCD_BACKLIGHT;
    // Send a dummy command to update backlight state
    lcd_send_byte(0x00, LCD_COMMAND);
}

void lcd_backlight_off(void) {
    lcd_backlight_state = LCD_NOBACKLIGHT;
    // Send a dummy command to update backlight state
    lcd_send_byte(0x00, LCD_COMMAND);
}

void lcd_create_char(uint8_t location, uint8_t charmap[]) {
    location &= 0x7; // Only 8 locations (0-7)
    lcd_send_byte(LCD_SETCGRAMADDR | (location << 3), LCD_COMMAND);
    for (int i = 0; i < 8; i++) {
        lcd_send_byte(charmap[i], LCD_CHARACTER);
    }
}