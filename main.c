#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "lcd_driver.h"
#include "rfid_driver.h"
#include "water_sensor.h"
#include "potentiometer.h"
#include "pump_driver.h"

// I2C Configuration
#define I2C_SDA_PIN 0
#define I2C_SCL_PIN 1
#define I2C_PORT i2c0

// Sensor Configuration
#define WATER_SENSOR_PIN 26  // GP26 = ADC0
#define POTENTIOMETER_PIN 27 // GP27 = ADC1

// Touch Button Configuration
#define TOUCH_PIN 2

// UV LED Configuration
#define UV_LED_PIN 3

// H-Bridge Configuration (L298N typical pinout)
#define HBRIDGE_IN1 10
#define HBRIDGE_IN2 11
#define HBRIDGE_IN3 12
#define HBRIDGE_IN4 13
#define HBRIDGE_ENA 14
#define HBRIDGE_ENB 15

// Water sensor target values
#define TARGET_ADC 1600
#define ADC_TOLERANCE 150
#define AUTO_FILL_TARGET 1200  // Drain to this level (or lower) before retrying

// Display timing
#define OCR_DISPLAY_DURATION 10000  // Show OCR text for 10 seconds initially
#define OCR_WAIT_TIMEOUT 10000      // Wait up to 10 seconds for OCR text after winning
#define GAME_WON_DISPLAY_CYCLE 3000 // 3 seconds per display when game is won

// Global flags
volatile bool touch_detected = false;
volatile bool pumps_locked = false;
volatile bool auto_fill_mode = false;
volatile bool system_ready = false;
volatile bool ocr_requested = false;
volatile bool showing_ocr_text = false;
volatile bool game_won = false;
volatile bool system_needs_restart = false;
volatile bool waiting_for_ocr = false;  // NEW: Track if we're waiting for OCR response

// Buffer for OCR text
#define MAX_OCR_TEXT 64
char ocr_text_buffer[MAX_OCR_TEXT] = {0};
volatile bool ocr_text_ready = false;

// Touch interrupt handler - IMMEDIATE ACTION
void touch_irq_handler(uint gpio, uint32_t events) {
    if (gpio == TOUCH_PIN && system_ready) {
        touch_detected = true;
        
        // If game is already won, trigger restart
        if (game_won) {
            system_needs_restart = true;
            printf("\n[INTERRUPT] Touch detected in WIN state - System will restart!\n");
        } else {
            pumps_locked = true;  // Temporarily lock pumps until main loop processes
            // IMMEDIATE ACTION: Stop pumps instantly in the interrupt
            pump_stop_all();
            printf("\n[INTERRUPT] Touch detected! Pumps stopped immediately!\n");
        }
    }
}

// Function to check if water level is at target
bool check_water_level(uint16_t adc_value) {
    int16_t diff = adc_value - TARGET_ADC;
    if (diff < 0) diff = -diff;
    return (diff <= ADC_TOLERANCE);
}

// Function to check if auto-fill target is reached (drain until LOWER than target)
bool check_auto_fill_target(uint16_t adc_value) {
    return (adc_value <= AUTO_FILL_TARGET);
}

// Function to check for incoming serial data (OCR text)
void check_serial_input() {
    static char line_buffer[MAX_OCR_TEXT + 10];
    static int buffer_pos = 0;
    
    // Check if data is available
    int c = getchar_timeout_us(0);  // Non-blocking read
    
    while (c != PICO_ERROR_TIMEOUT) {
        if (c == '\n' || c == '\r') {
            // End of line - process the buffer
            if (buffer_pos > 0) {
                line_buffer[buffer_pos] = '\0';
                
                // Check if it's a TEXT: message
                if (strncmp(line_buffer, "TEXT:", 5) == 0) {
                    // Extract the text after "TEXT:"
                    strncpy(ocr_text_buffer, line_buffer + 5, MAX_OCR_TEXT - 1);
                    ocr_text_buffer[MAX_OCR_TEXT - 1] = '\0';
                    ocr_text_ready = true;
                    printf("[SERIAL] Received OCR text: '%s'\n", ocr_text_buffer);
                }
                buffer_pos = 0;  // Reset buffer
            }
        } else if (buffer_pos < MAX_OCR_TEXT + 9) {
            // Add character to buffer
            line_buffer[buffer_pos++] = (char)c;
        }
        
        // Get next character
        c = getchar_timeout_us(0);
    }
}

// Function to reset all game state variables
void reset_game_state() {
    touch_detected = false;
    pumps_locked = false;
    auto_fill_mode = false;
    ocr_requested = false;
    showing_ocr_text = false;
    game_won = false;
    system_needs_restart = false;
    ocr_text_ready = false;
    waiting_for_ocr = false;
    memset(ocr_text_buffer, 0, MAX_OCR_TEXT);
    
    // Turn off UV LED and stop all pumps
    gpio_put(UV_LED_PIN, 0);
    pump_stop_all();
    
    printf("\n[RESET] All game state variables reset\n");
}

int main() {
    stdio_init_all();
    
    // Initialize I2C for LCD
    i2c_init(I2C_PORT, 100 * 1000);
    gpio_set_function(I2C_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA_PIN);
    gpio_pull_up(I2C_SCL_PIN);
    
    // Initialize LCD
    lcd_init();
    
    // Initialize Water Sensor (ADC0)
    water_sensor_init(WATER_SENSOR_PIN);
    
    // Initialize Potentiometer (ADC1)
    potentiometer_init(POTENTIOMETER_PIN);
    
    // Initialize Pump Controller
    pump_init(HBRIDGE_IN1, HBRIDGE_IN2, HBRIDGE_IN3, HBRIDGE_IN4, HBRIDGE_ENA, HBRIDGE_ENB);
    
    // Initialize Touch Button
    gpio_init(TOUCH_PIN);
    gpio_set_dir(TOUCH_PIN, GPIO_IN);
    gpio_pull_up(TOUCH_PIN);
    gpio_set_irq_enabled_with_callback(
        TOUCH_PIN,
        GPIO_IRQ_EDGE_FALL,
        true,
        &touch_irq_handler
    );
    
    // Initialize UV LED
    gpio_init(UV_LED_PIN);
    gpio_set_dir(UV_LED_PIN, GPIO_OUT);
    gpio_put(UV_LED_PIN, 0);
    
    // Initialize RFID Reader
    rfid_init();
    
    printf("\n=== RFID Water Control System with Touch & UV LED ===\n");
    printf("[INIT] All hardware initialized\n");
    
    // MAIN RESTART LOOP - Returns here after winning
    while (true) {
        // Reset game state
        reset_game_state();
        system_ready = true;
        
        printf("\n=== STARTING NEW GAME SESSION ===\n");
        
        lcd_clear();
        lcd_write_line(0, "Water Control");
        lcd_write_line(1, "System Init...");
        sleep_ms(2000);
        
        lcd_clear();
        lcd_write_line(0, "System Ready");
        lcd_write_line(1, "Scan RFID card");
        printf("\n=== Waiting for RFID card... ===\n\n");
        sleep_ms(1000);
        
        int counter = 0;
        bool card_scanned = false;
        
        // Wait for card scan ONCE
        while (!card_scanned) {
            rfid_status_t card_status = rfid_is_card_present();
            
            if (card_status == RFID_OK) {
                card_scanned = true;
                lcd_clear();
                lcd_write_line(0, "Card Detected!");
                lcd_write_line(1, "Access Granted");
                printf("\n[%04d] *** RFID CARD SCANNED - SUCCESS ***\n", counter);
                
                rfid_uid_t uid;
                if (rfid_read_card_uid(&uid) == RFID_OK) {
                    char uid_str[32];
                    rfid_uid_to_string(&uid, uid_str);
                    printf("[%04d] Card UID: %s\n", counter, uid_str);
                }
                sleep_ms(2000);
            } else {
                sleep_ms(200);
                static int dots = 0;
                dots = (dots + 1) % 4;
                char msg[20];
                sprintf(msg, "Scanning%.*s", dots, "...");
                lcd_write_line(1, msg);
            }
            counter++;
        }
        
        printf("\n[SYSTEM] Card authenticated!\n");
        printf("[SYSTEM] Starting water control system...\n\n");
        
        lcd_clear();
        lcd_write_line(0, "System Active");
        lcd_write_line(1, "Control Enabled");
        sleep_ms(2000);
        
        int display_counter = 0;
        uint32_t ocr_display_start = 0;
        uint32_t ocr_wait_start = 0;  // Track when we started waiting for OCR
        
        // Main control loop
        while (!system_needs_restart) {
            // Check for incoming serial data (OCR results)
            check_serial_input();
            
            // Handle OCR text display
            if (ocr_text_ready && !showing_ocr_text) {
                showing_ocr_text = true;
                ocr_display_start = to_ms_since_boot(get_absolute_time());
                ocr_text_ready = false;
                waiting_for_ocr = false;  // Stop waiting, we got the text!
                display_counter = 0;  // Reset counter to start rotation fresh
                
                printf("[OCR] Displaying text on LCD: '%s'\n", ocr_text_buffer);
                printf("[OCR] Text received! Starting display rotation.\n");
            }
            
            // Check if OCR wait timeout has elapsed (10 seconds)
            if (waiting_for_ocr && game_won) {
                uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - ocr_wait_start;
                if (elapsed >= OCR_WAIT_TIMEOUT) {
                    waiting_for_ocr = false;
                    display_counter = 0;  // Reset counter to start rotation fresh
                    printf("[OCR] Wait timeout (10 seconds) - starting display rotation without OCR text\n");
                }
            }
            
            // Check if OCR display duration has elapsed (but keep showing in rotation)
            if (showing_ocr_text && game_won) {
                uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - ocr_display_start;
                if (elapsed >= OCR_DISPLAY_DURATION) {
                    // Don't hide OCR text, just mark that initial display is done
                    // Text will still appear in display rotation
                    printf("[OCR] Initial display timeout - will rotate with other displays\n");
                }
            }
            
            // Read sensors
            water_sensor_reading_t water = water_sensor_read();
            potentiometer_reading_t pot = potentiometer_read();
            
            // AUTO-FILL MODE: Check if target reached
            if (auto_fill_mode) {
                if (check_auto_fill_target(water.raw_adc)) {
                    // Auto-fill target reached! Return to potentiometer control (REPLAY)
                    auto_fill_mode = false;
                    pumps_locked = false;  // UNLOCK pumps - return to game mode
                    pump_stop_all();
                    
                    lcd_clear();
                    lcd_write_line(0, "Level Reset!");
                    lcd_write_line(1, "Try Again!");
                    
                    printf("\n[AUTO-FILL] ✓✓✓ TARGET LEVEL REACHED (drained to %d)! ✓✓✓\n", AUTO_FILL_TARGET);
                    printf("[AUTO-FILL] ADC value: %d (drained below %d)\n", water.raw_adc, AUTO_FILL_TARGET);
                    printf("[AUTO-FILL] PUMPS UNLOCKED - Returning to potentiometer control\n");
                    printf("[AUTO-FILL] Game restarted - try to reach target %d again!\n", TARGET_ADC);
                    
                    sleep_ms(3000);
                    display_counter = 0;
                } else {
                    // Still filling - keep Pump 2 running
                    pump_control(-1);  // Force Pump 2 ON (CCW direction)
                }
            } else if (!pumps_locked) {
                // Normal mode: Control pumps based on potentiometer
                pump_control(pot.direction);
            }
            
            // IMMEDIATE TOUCH CHECK - Handle touch button press with high priority
            if (touch_detected) {
                touch_detected = false;
                
                // If already won, restart system
                if (game_won) {
                    printf("\n[TOUCH] Touch pressed in WIN state - Restarting system!\n");
                    break;  // Exit control loop to restart
                }
                
                // Re-read water sensor for accurate check
                water = water_sensor_read();
                
                printf("\n[TOUCH] Touch button pressed! IMMEDIATE INTERRUPT\n");
                printf("[TOUCH] Checking water level...\n");
                printf("[TOUCH] Current ADC: %d | Target: %d +/- %d\n", 
                       water.raw_adc, TARGET_ADC, ADC_TOLERANCE);
                
                lcd_clear();
                lcd_write_line(0, "Touch Detected");
                lcd_write_line(1, "Checking...");
                sleep_ms(500);
                
                if (check_water_level(water.raw_adc)) {
                    // SUCCESS - WINNING PHASE: Lock pumps and turn ON UV LED
                    pumps_locked = true;  // Keep locked permanently
                    auto_fill_mode = false;
                    game_won = true;
                    waiting_for_ocr = true;  // Start waiting for OCR
                    ocr_wait_start = to_ms_since_boot(get_absolute_time());
                    pump_stop_all();
                    gpio_put(UV_LED_PIN, 1);  // UV LED ON = YOU WIN!
                    
                    lcd_clear();
                    lcd_write_line(0, "YOU WIN!");
                    lcd_write_line(1, "Reading UV...");
                    
                    printf("[TOUCH] ✓✓✓ SUCCESS - Water level at target! ✓✓✓\n");
                    printf("[TOUCH] ✓ WINNING PHASE - PUMPS LOCKED OFF\n");
                    printf("[TOUCH] ✓ UV LED turned ON - GAME WON!\n");
                    printf("[TOUCH] ADC value: %d (within range %d-%d)\n", 
                           water.raw_adc, TARGET_ADC - ADC_TOLERANCE, TARGET_ADC + ADC_TOLERANCE);
                    
                    // Request OCR reading from Python
                    printf("OCR_REQUEST\n");
                    fflush(stdout);  // Ensure the message is sent immediately
                    ocr_requested = true;
                    printf("[TOUCH] OCR request sent - waiting up to 10 seconds for text...\n");
                    
                    sleep_ms(1000);  // Brief pause to show "Reading UV..." message
                } else {
                    // FAILED - Start AUTO-FILL MODE (refill and retry)
                    auto_fill_mode = true;
                    pumps_locked = false;  // Unlock to allow auto-fill
                    gpio_put(UV_LED_PIN, 0);  // Keep LED off - not winning yet
                    
                    lcd_clear();
                    lcd_write_line(0, "Draining...");
                    lcd_write_line(1, "Resetting Level");
                    
                    printf("[TOUCH] ✗ FAILED - Water level NOT at target!\n");
                    printf("[TOUCH] Starting AUTO-DRAIN MODE (drain and retry)\n");
                    printf("[TOUCH] Pump 2 (ENB) will run until ADC <= %d\n", AUTO_FILL_TARGET);
                    printf("[TOUCH] Current ADC: %d | Target: %d | Drain-to Level: %d\n", 
                           water.raw_adc, TARGET_ADC, AUTO_FILL_TARGET);
                    printf("[TOUCH] After draining, you can try again with potentiometer!\n");
                    
                    // Immediately start Pump 2
                    pump_control(-1);  // -1 = Pump 2 ON
                    sleep_ms(2000);
                }
                
                display_counter = 0;
            }
            
            // Display logic for GAME WON state
            // If waiting for OCR, show waiting message
            if (game_won && waiting_for_ocr) {
                lcd_clear();
                lcd_write_line(0, "Reading UV...");
                
                // Show countdown or dots animation
                uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - ocr_wait_start;
                uint32_t remaining = (OCR_WAIT_TIMEOUT - elapsed) / 1000;
                lcd_printf(1, "Wait: %lus", remaining);
                
                printf("[%04d] WAITING FOR OCR | Timeout in %lu seconds\n",
                       display_counter, remaining);
                       
            // Once OCR received or timeout, start display rotation
            } else if (game_won) {
                // Cycles through: WIN message with UV status -> OCR text -> Restart prompt
                int mode = display_counter % 4;
                lcd_clear();
                
                if (mode == 0) {
                    // Show YOU WIN with UV LED status
                    lcd_write_line(0, "YOU WIN!");
                    lcd_printf(1, "UV LED: %s", gpio_get(UV_LED_PIN) ? "ON" : "OFF");
                    printf("[%04d] GAME WON | UV LED: %s | Water=%.1f%%\n",
                           display_counter / 4, gpio_get(UV_LED_PIN) ? "ON" : "OFF", 
                           water.percentage);
                           
                } else if (mode == 1 && strlen(ocr_text_buffer) > 0) {
                    // Show OCR text if available
                    lcd_write_line(0, "UV TEXT:");
                    if (strlen(ocr_text_buffer) > 16) {
                        char line1[17] = {0};
                        strncpy(line1, ocr_text_buffer, 16);
                        lcd_write_line(1, line1);
                    } else {
                        lcd_write_line(1, ocr_text_buffer);
                    }
                    printf("[%04d] GAME WON | Showing OCR: '%s'\n",
                           display_counter / 4, ocr_text_buffer);
                           
                } else if (mode == 2 && strlen(ocr_text_buffer) > 16) {
                    // Show second line of OCR text if it's long
                    lcd_write_line(0, "UV TEXT (cont):");
                    char line2[17] = {0};
                    strncpy(line2, ocr_text_buffer + 16, 16);
                    lcd_write_line(1, line2);
                    printf("[%04d] GAME WON | Showing OCR (cont): '%s'\n",
                           display_counter / 4, line2);
                           
                } else {
                    // Show restart prompt
                    lcd_write_line(0, "Press Touch");
                    lcd_write_line(1, "To Restart");
                    printf("[%04d] GAME WON | Waiting for restart...\n",
                           display_counter / 4);
                }
                
                display_counter++;
                
            } else if (!showing_ocr_text) {
                // Display cycling with shorter delays for more responsive touch detection
                int mode = display_counter % 3;
                lcd_clear();
                
                if (mode == 0) {
                    lcd_printf(0, "Target:%d", TARGET_ADC);
                    if (auto_fill_mode) {
                        lcd_write_line(1, "DRAINING...");
                    } else {
                        lcd_write_line(1, "Playing...");
                    }
                    
                    const char* status = auto_fill_mode ? "DRAIN" : "ACTIVE";
                    printf("[%04d] Target=%d | Water=ADC:%d (%.1f%%) | UV:%s | Status:%s ",
                           display_counter / 3, TARGET_ADC, water.raw_adc, water.percentage,
                           gpio_get(UV_LED_PIN) ? "ON" : "OFF", status);
                           
                } else if (mode == 1) {
                    lcd_printf(0, "Water: %.1f%%", water.percentage);
                    lcd_printf(1, "ADC:%d V:%.2f", water.raw_adc, water.voltage);
                    
                    const char* status = auto_fill_mode ? "DRAIN" : "ACTIVE";
                    printf("[%04d] Water: ADC=%d V=%.2fV %.1f%% | Pot=%.1f%% | Status:%s ",
                           display_counter / 3, water.raw_adc, water.voltage, 
                           water.percentage, pot.percentage, status);
                           
                } else {
                    if (auto_fill_mode) {
                        lcd_printf(0, "Draining...");
                        lcd_printf(1, "%d->%d", water.raw_adc, AUTO_FILL_TARGET);
                        printf("[%04d] DRAIN | Current=%d Target<=%d | PUMP2=ON ",
                               display_counter / 3, water.raw_adc, AUTO_FILL_TARGET);
                    } else {
                        lcd_printf(0, "Pot: %.1f%%", pot.percentage);
                        pump_state_t pump_state = pump_get_state();
                        
                        if (pump_state == PUMP_1_ON) {
                            lcd_write_line(1, "Pump 1: ON");
                            printf("[%04d] Pot=%.1f%% Dir=CW | PUMP1=ON ",
                                   display_counter / 3, pot.percentage);
                        } else if (pump_state == PUMP_2_ON) {
                            lcd_write_line(1, "Pump 2: ON");
                            printf("[%04d] Pot=%.1f%% Dir=CCW | PUMP2=ON ",
                                   display_counter / 3, pot.percentage);
                        } else {
                            lcd_write_line(1, "Pumps: OFF");
                            printf("[%04d] Pot=%.1f%% Dir=CENTER | PUMPS=OFF ",
                                   display_counter / 3, pot.percentage);
                        }
                    }
                }
                
                printf("| Water=%.1f%%\n", water.percentage);
                display_counter++;
            }
            
            // Handle initial OCR text display (first 10 seconds after winning)
            if (showing_ocr_text && !game_won) {
                uint32_t elapsed = to_ms_since_boot(get_absolute_time()) - ocr_display_start;
                if (elapsed < OCR_DISPLAY_DURATION) {
                    lcd_clear();
                    lcd_write_line(0, "UV TEXT:");
                    
                    // Split text if too long for one line
                    if (strlen(ocr_text_buffer) > 16) {
                        char line1[17] = {0};
                        strncpy(line1, ocr_text_buffer, 16);
                        lcd_write_line(1, line1);
                    } else {
                        lcd_write_line(1, ocr_text_buffer);
                    }
                }
            }
            
            // Shorter delay with touch checking for immediate response
            // Don't increment counter while waiting for OCR
            // Longer delay when game is won to allow reading messages
            if (!waiting_for_ocr) {
                int delay_iterations = game_won ? 30 : 20;  // 3 seconds vs 2 seconds
                for (int i = 0; i < delay_iterations; i++) {
                    if (touch_detected || system_needs_restart) break;
                    check_serial_input();  // Check for OCR results during delay
                    sleep_ms(100);
                }
            } else {
                // While waiting for OCR, check more frequently
                for (int i = 0; i < 10; i++) {  // 1 second
                    if (touch_detected || system_needs_restart || !waiting_for_ocr) break;
                    check_serial_input();  // Check for OCR results during delay
                    sleep_ms(100);
                }
                display_counter++;  // Still increment to update countdown
            }
        }
        
        // System will restart - show message
        printf("\n[SYSTEM] === RESTARTING - Returning to RFID scan ===\n");
        lcd_clear();
        lcd_write_line(0, "Restarting...");
        lcd_write_line(1, "Please wait");
        sleep_ms(2000);
        
        // Loop will restart from beginning (RFID scan)
    }
    
    return 0;
}