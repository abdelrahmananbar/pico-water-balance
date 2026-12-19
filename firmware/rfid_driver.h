#ifndef RFID_DRIVER_H
#define RFID_DRIVER_H

#include "pico/stdlib.h"
#include <stdbool.h>

// RFID pin definitions
#define RFID_CS_PIN   17  // SDA/SS (Chip Select)
#define RFID_SCK_PIN  18  // SCK (Clock)
#define RFID_MOSI_PIN 19  // MOSI (Master Out Slave In)
#define RFID_MISO_PIN 16  // MISO (Master In Slave Out)
#define RFID_RST_PIN  20  // RST (Reset)

// Card UID structure
typedef struct {
    uint8_t size;         // UID size (typically 4 bytes for MIFARE Classic)
    uint8_t uid[10];      // UID bytes (max 10 for compatibility)
    uint8_t sak;          // SAK (Select Acknowledge) byte
} rfid_uid_t;

// RFID status codes
typedef enum {
    RFID_OK = 0,          // Success - card detected
    RFID_NO_CARD,         // No card detected
    RFID_ERROR,           // Communication error
    RFID_COLLISION,       // Multiple cards detected
    RFID_TIMEOUT          // Operation timeout
} rfid_status_t;

// Initialization and configuration
void rfid_init(void);
bool rfid_check_version(void);
uint8_t rfid_get_version(void);
void rfid_reset(void);

// Antenna control
void rfid_antenna_on(void);
void rfid_antenna_off(void);

// Card detection - simple presence check
// Returns RFID_OK if ANY card is present, RFID_NO_CARD otherwise
rfid_status_t rfid_is_card_present(void);

// Optional: Read card UID if you need it for display
rfid_status_t rfid_read_card_uid(rfid_uid_t *uid);

// Utility functions
void rfid_uid_to_string(rfid_uid_t *uid, char *str_buffer);

#endif // RFID_DRIVER_H