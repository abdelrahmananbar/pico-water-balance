/*
 * Station 4: The Abyssal Balance
 *
 * A Raspberry Pi Pico escape-room puzzle. The player scans an RFID card, then
 * uses a potentiometer to run two pumps until the water in the tank reaches a
 * target level, and presses the touch button to check it. On the right level
 * a UV LED reveals a hidden clue, and the Pico asks a Python program on the
 * host computer to read that clue with a camera and send the text back for
 * the LCD. On the wrong level the tank is drained and the player tries again.
 *
 * The pump driver, the water sensor and the LCD declarations live in this
 * file; the LCD, RFID and potentiometer drivers are in their own .c files.
 *
 * Serial protocol (USB, 115200 baud), one message per line:
 *   Pico -> host   OCR_REQUEST       the UV LED is on, read the clue
 *   host -> Pico   TEXT:<clue>       the text the camera read
 * Every other line the Pico prints is a log message for people.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"

#include "potentiometer.h"
#include "rfid_driver.h"

/* ---------------------------------------------------------------- pins */

#define I2C_PORT          i2c0
#define I2C_SDA_PIN       0
#define I2C_SCL_PIN       1
#define TOUCH_PIN         2     /* check the level (falling edge) */
#define UV_LED_PIN        3
#define RESTART_PIN       4     /* back to the card scan (falling edge) */
#define HBRIDGE_IN1       10    /* pump 1 direction */
#define HBRIDGE_IN2       11
#define HBRIDGE_IN3       12    /* pump 2 direction */
#define HBRIDGE_IN4       13
#define HBRIDGE_ENA       14    /* pump 1 speed (PWM) */
#define HBRIDGE_ENB       15    /* pump 2 speed (PWM) */
#define WATER_SENSOR_PIN  26    /* ADC0 */
#define POTENTIOMETER_PIN 27    /* ADC1 */

/* ---------------------------------------------------------------- game settings */

#define TARGET_ADC        1600  /* the level the player has to reach */
#define ADC_TOLERANCE     150   /* how far from it still counts */
#define DRAIN_TO_ADC      1200  /* after a miss, drain to this level or lower */
#define PUMP_DUTY_PERCENT 100   /* pump speed */
#define OCR_TIMEOUT_MS    10000 /* how long to wait for the clue text */
#define DEBOUNCE_MS       250
#define LOOP_MS           100   /* control loop period */
#define LOG_EVERY_LOOPS   10    /* one status line a second */

/* ---------------------------------------------------------------- LCD (lcd_driver.c) */

/* 20x4 character LCD behind a PCF8574 I2C backpack at address 0x27. */
#define LCD_COLUMNS 20
void lcd_init(void);
void lcd_clear(void);
void lcd_write_line(uint8_t line, const char *text);        /* pads the line with spaces */
void lcd_printf(uint8_t line, const char *format, ...);

/* Writes all four lines at once. Overwriting instead of clearing avoids flicker. */
static void lcd_show(const char *l0, const char *l1, const char *l2, const char *l3) {
    lcd_write_line(0, l0);
    lcd_write_line(1, l1);
    lcd_write_line(2, l2);
    lcd_write_line(3, l3);
}

/* ---------------------------------------------------------------- water sensor */

typedef struct {
    uint16_t raw_adc;   /* 0-4095 */
    float voltage;      /* 0-3.3 V */
    float percentage;   /* 0-100 % */
} water_reading_t;

static uint water_adc_input;

static void water_sensor_init(uint pin) {
    adc_init();
    adc_gpio_init(pin);
    water_adc_input = pin - 26;
}

static water_reading_t water_sensor_read(void) {
    /* the potentiometer shares the ADC, so select the input every time */
    adc_select_input(water_adc_input);
    water_reading_t r;
    r.raw_adc = adc_read();
    r.voltage = r.raw_adc * 3.3f / 4095.0f;
    r.percentage = r.voltage / 3.3f * 100.0f;
    return r;
}

/* ---------------------------------------------------------------- pumps (L298N) */

/*
 * Pump 1 fills the tank and pump 2 drains it. Each runs one way only, so its
 * direction pins are set once and the enable pin's PWM turns it on and off.
 * ENA (GP14) and ENB (GP15) are the two channels of PWM slice 7.
 */
typedef enum { PUMPS_OFF, PUMP_1_ON, PUMP_2_ON } pump_state_t;

#define PWM_WRAP 9999   /* 125 MHz / 12.5 / 10000 = 1 kHz */

static volatile pump_state_t pump_state = PUMPS_OFF;

static void pump_init(void) {
    const uint direction_pins[] = {HBRIDGE_IN1, HBRIDGE_IN2, HBRIDGE_IN3, HBRIDGE_IN4};
    for (int i = 0; i < 4; i++) {
        gpio_init(direction_pins[i]);
        gpio_set_dir(direction_pins[i], GPIO_OUT);
    }
    gpio_put(HBRIDGE_IN1, 1);
    gpio_put(HBRIDGE_IN2, 0);
    gpio_put(HBRIDGE_IN3, 1);
    gpio_put(HBRIDGE_IN4, 0);

    gpio_set_function(HBRIDGE_ENA, GPIO_FUNC_PWM);
    gpio_set_function(HBRIDGE_ENB, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(HBRIDGE_ENA);
    pwm_config config = pwm_get_default_config();
    pwm_config_set_clkdiv(&config, 12.5f);
    pwm_config_set_wrap(&config, PWM_WRAP);
    pwm_init(slice, &config, true);
    pwm_set_gpio_level(HBRIDGE_ENA, 0);
    pwm_set_gpio_level(HBRIDGE_ENB, 0);
}

/* Safe to call from an interrupt. */
static void pump_set(pump_state_t state) {
    const uint16_t on = (uint16_t) ((PWM_WRAP + 1) * PUMP_DUTY_PERCENT / 100);
    pwm_set_gpio_level(HBRIDGE_ENA, state == PUMP_1_ON ? on : 0);
    pwm_set_gpio_level(HBRIDGE_ENB, state == PUMP_2_ON ? on : 0);
    pump_state = state;
}

/* The potentiometer's direction: +1 fills, -1 drains, 0 stops. */
static void pump_follow(int8_t direction) {
    pump_set(direction > 0 ? PUMP_1_ON : direction < 0 ? PUMP_2_ON : PUMPS_OFF);
}

static const char *pump_text(pump_state_t state) {
    switch (state) {
        case PUMP_1_ON: return "Pump 1 filling";
        case PUMP_2_ON: return "Pump 2 draining";
        default: return "Pumps off";
    }
}

/* ---------------------------------------------------------------- buttons */

static volatile bool touch_pressed = false;
static volatile bool restart_pressed = false;
static volatile bool buttons_armed = false;   /* ignore presses until a game starts */

/*
 * The Pico SDK keeps one GPIO interrupt callback per core, so both buttons
 * share this one. It stops the pumps straight away and leaves the rest to the
 * main loop; nothing here blocks or prints.
 */
static void button_irq(uint gpio, uint32_t events) {
    (void) events;
    static uint32_t last_touch_ms = 0, last_restart_ms = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (!buttons_armed) return;
    if (gpio == TOUCH_PIN && now - last_touch_ms >= DEBOUNCE_MS) {
        last_touch_ms = now;
        pump_set(PUMPS_OFF);
        touch_pressed = true;
    } else if (gpio == RESTART_PIN && now - last_restart_ms >= DEBOUNCE_MS) {
        last_restart_ms = now;
        pump_set(PUMPS_OFF);
        gpio_put(UV_LED_PIN, 0);
        restart_pressed = true;
    }
}

static void button_init(uint pin) {
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);
}

/* ---------------------------------------------------------------- clue text from the host */

#define MAX_CLUE 64

/*
 * Reads whatever has arrived on USB serial without blocking. Returns true
 * when a complete "TEXT:" line has been copied into `clue`.
 */
static bool read_clue(char *clue) {
    static char line[MAX_CLUE + 8];
    static int length = 0;
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\n' || c == '\r') {
            line[length] = '\0';
            bool is_clue = strncmp(line, "TEXT:", 5) == 0;
            if (is_clue) {
                size_t n = strlen(line + 5);
                if (n > MAX_CLUE - 1) n = MAX_CLUE - 1;
                memcpy(clue, line + 5, n);
                clue[n] = '\0';
            }
            length = 0;
            if (is_clue) return true;
        } else if (length < (int) sizeof line - 1) {
            line[length++] = (char) c;
        }
    }
    return false;
}

/* Shows the clue on lines 1 and 2, split at a space when it is too long for one. */
static void show_clue(const char *clue) {
    char first[LCD_COLUMNS + 1] = "", second[LCD_COLUMNS + 1] = "";
    size_t n = strlen(clue);
    if (n <= LCD_COLUMNS) {
        strcpy(first, clue);
    } else {
        size_t cut = LCD_COLUMNS;
        while (cut > 0 && clue[cut] != ' ') cut--;
        if (cut == 0) cut = LCD_COLUMNS;
        memcpy(first, clue, cut);
        first[cut] = '\0';
        const char *rest = clue + cut + (clue[cut] == ' ');
        strncpy(second, rest, LCD_COLUMNS);
        second[LCD_COLUMNS] = '\0';
    }
    lcd_show("YOU WIN! The clue:", first, second, "Touch to play again");
}

/* ---------------------------------------------------------------- game */

typedef enum {
    PLAYING,    /* the potentiometer drives the pumps */
    DRAINING,   /* a miss: pump 2 drains to DRAIN_TO_ADC, then back to PLAYING */
    WON,        /* the UV LED is on; waiting for or showing the clue */
} phase_t;

static bool level_is_right(uint16_t adc) {
    int diff = (int) adc - TARGET_ADC;
    return diff >= -ADC_TOLERANCE && diff <= ADC_TOLERANCE;
}

static uint32_t now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

/* Waits for a card. Returns false if the restart button was pressed instead. */
static bool wait_for_card(void) {
    lcd_show("The Abyssal Balance", "", "Scan your card", "");
    printf("[RFID] Waiting for a card\n");
    int dots = 0;
    while (!restart_pressed) {
        if (rfid_is_card_present() == RFID_OK) {
            rfid_uid_t uid;
            if (rfid_read_card_uid(&uid) == RFID_OK) {
                char text[32];
                rfid_uid_to_string(&uid, text);
                printf("[RFID] Card %s\n", text);
            }
            lcd_show("The Abyssal Balance", "", "Card accepted", "");
            sleep_ms(1500);
            return true;
        }
        dots = (dots + 1) % 4;
        lcd_printf(3, "%.*s", dots, "...");
        sleep_ms(200);
    }
    return false;
}

/* One game, from the card scan until the player restarts. */
static void play(void) {
    char clue[MAX_CLUE] = "";
    phase_t phase = PLAYING;
    uint32_t won_at = 0;
    bool clue_shown = false;

    lcd_show("Fill the tank to", "the marked level,", "then touch to check", "");
    sleep_ms(2500);
    printf("[GAME] Started. Target %d +/- %d\n", TARGET_ADC, ADC_TOLERANCE);

    for (int tick = 0; !restart_pressed; tick++) {
        water_reading_t water = water_sensor_read();
        potentiometer_reading_t pot = potentiometer_read();

        if (touch_pressed) {
            touch_pressed = false;
            if (phase == WON) {
                printf("[GAME] Touch after winning: new game\n");
                return;
            }
            if (phase == PLAYING) {
                printf("[TOUCH] Level %d, target %d +/- %d\n", water.raw_adc, TARGET_ADC, ADC_TOLERANCE);
                if (level_is_right(water.raw_adc)) {
                    phase = WON;
                    won_at = now_ms();
                    gpio_put(UV_LED_PIN, 1);
                    printf("[GAME] Right level: UV LED on\n");
                    printf("OCR_REQUEST\n");
                    fflush(stdout);
                } else {
                    phase = DRAINING;
                    printf("[GAME] Wrong level: draining to %d\n", DRAIN_TO_ADC);
                }
            }
            /* a touch while draining is ignored; the drain carries on */
        }

        switch (phase) {
            case PLAYING:
                pump_follow(pot.direction);
                lcd_printf(0, "Target %4d +/-%d", TARGET_ADC, ADC_TOLERANCE);
                lcd_printf(1, "Water  %4d  %5.1f%%", water.raw_adc, water.percentage);
                lcd_write_line(2, pump_text(pump_state));
                lcd_write_line(3, "Touch to check");
                break;

            case DRAINING:
                if (water.raw_adc <= DRAIN_TO_ADC) {
                    pump_set(PUMPS_OFF);
                    phase = PLAYING;
                    printf("[GAME] Drained to %d: try again\n", water.raw_adc);
                    lcd_show("Tank drained.", "", "Try again!", "");
                    sleep_ms(2000);
                    touch_pressed = false;   /* drop presses made during the message */
                    continue;
                }
                pump_set(PUMP_2_ON);
                lcd_write_line(0, "Not quite. Draining");
                lcd_printf(1, "Water  %4d -> %d", water.raw_adc, DRAIN_TO_ADC);
                lcd_write_line(2, pump_text(pump_state));
                lcd_write_line(3, "Then try again");
                break;

            case WON:
                pump_set(PUMPS_OFF);
                if (!clue_shown && read_clue(clue)) {
                    printf("[OCR] Clue: %s\n", clue);
                    show_clue(clue);
                    clue_shown = true;
                } else if (!clue_shown) {
                    uint32_t waited = now_ms() - won_at;
                    if (waited < OCR_TIMEOUT_MS) {
                        lcd_show("YOU WIN!", "The UV light is on.", "Reading the clue...", "");
                        lcd_printf(3, "%lus", (unsigned long) ((OCR_TIMEOUT_MS - waited + 999) / 1000));
                    } else {
                        printf("[OCR] No text after %d s\n", OCR_TIMEOUT_MS / 1000);
                        lcd_show("YOU WIN!", "Read the clue under", "the UV light.", "Touch to play again");
                        clue_shown = true;
                    }
                }
                break;
        }

        if (tick % LOG_EVERY_LOOPS == 0) {
            printf("[STATUS] water=%d (%.1f%%) pot=%.0f%% %s uv=%s\n", water.raw_adc, water.percentage,
                   pot.percentage, pump_text(pump_state), gpio_get(UV_LED_PIN) ? "on" : "off");
        }
        sleep_ms(LOOP_MS);
    }
}

int main(void) {
    stdio_init_all();

    i2c_init(I2C_PORT, 100 * 1000);
    gpio_set_function(I2C_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA_PIN);
    gpio_pull_up(I2C_SCL_PIN);
    lcd_init();

    water_sensor_init(WATER_SENSOR_PIN);
    potentiometer_init(POTENTIOMETER_PIN);
    pump_init();

    gpio_init(UV_LED_PIN);
    gpio_set_dir(UV_LED_PIN, GPIO_OUT);
    gpio_put(UV_LED_PIN, 0);

    button_init(TOUCH_PIN);
    button_init(RESTART_PIN);
    gpio_set_irq_enabled_with_callback(TOUCH_PIN, GPIO_IRQ_EDGE_FALL, true, &button_irq);
    gpio_set_irq_enabled(RESTART_PIN, GPIO_IRQ_EDGE_FALL, true);

    rfid_init();
    printf("[INIT] Station 4 ready\n");

    while (true) {
        pump_set(PUMPS_OFF);
        gpio_put(UV_LED_PIN, 0);
        touch_pressed = restart_pressed = false;
        buttons_armed = true;

        if (wait_for_card()) play();

        pump_set(PUMPS_OFF);
        gpio_put(UV_LED_PIN, 0);
        printf("[GAME] Restarting\n");
        lcd_show("Restarting...", "", "", "");
        sleep_ms(1500);
    }
}
