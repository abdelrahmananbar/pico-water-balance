#include "rfid_driver.h"
#include "hardware/spi.h"
#include <stdio.h>
#include <string.h>

// MFRC522 Commands
#define PCD_IDLE        0x00    // No action
#define PCD_AUTHENT     0x0E    // Authentication
#define PCD_RECEIVE     0x08    // Receive data
#define PCD_TRANSMIT    0x04    // Transmit data
#define PCD_TRANSCEIVE  0x0C    // Transmit and receive data
#define PCD_RESETPHASE  0x0F    // Reset
#define PCD_CALCCRC     0x03    // Calculate CRC

// MFRC522 Registers
#define REG_COMMAND      0x01
#define REG_COM_IRQ      0x04
#define REG_DIV_IRQ      0x05
#define REG_ERROR        0x06
#define REG_STATUS2      0x08
#define REG_FIFO_DATA    0x09
#define REG_FIFO_LEVEL   0x0A
#define REG_CONTROL      0x0C
#define REG_BIT_FRAMING  0x0D
#define REG_COLL         0x0E
#define REG_MODE         0x11
#define REG_TX_CONTROL   0x14
#define REG_TX_ASK       0x15
#define REG_VERSION      0x37

// PICC Commands (Card Commands)
#define PICC_REQIDL     0x26    // Request command, Type A
#define PICC_REQALL     0x52    // Wake up command
#define PICC_ANTICOLL   0x93    // Anti-collision
#define PICC_SELECTTAG  0x93    // Select tag

// ========== Private Helper Functions ==========

static void rfid_write_register(uint8_t reg, uint8_t value) {
    uint8_t data[2];
    data[0] = (reg << 1) & 0x7E;  // Write mode
    data[1] = value;
    
    gpio_put(RFID_CS_PIN, 0);
    spi_write_blocking(spi0, data, 2);
    gpio_put(RFID_CS_PIN, 1);
}

static uint8_t rfid_read_register(uint8_t reg) {
    uint8_t data[2];
    data[0] = ((reg << 1) & 0x7E) | 0x80;  // Read mode
    data[1] = 0x00;
    
    gpio_put(RFID_CS_PIN, 0);
    spi_write_blocking(spi0, data, 1);
    spi_read_blocking(spi0, 0, &data[1], 1);
    gpio_put(RFID_CS_PIN, 1);
    
    return data[1];
}

static void rfid_set_bit_mask(uint8_t reg, uint8_t mask) {
    uint8_t tmp = rfid_read_register(reg);
    rfid_write_register(reg, tmp | mask);
}

static void rfid_clear_bit_mask(uint8_t reg, uint8_t mask) {
    uint8_t tmp = rfid_read_register(reg);
    rfid_write_register(reg, tmp & (~mask));
}

static rfid_status_t rfid_communicate(uint8_t command, uint8_t *send_data, 
                                      uint8_t send_len, uint8_t *recv_data, 
                                      uint16_t *recv_len) {
    uint8_t irq_en = 0x00;
    uint8_t wait_irq = 0x00;
    uint8_t n;
    uint16_t i;
    
    switch (command) {
        case PCD_AUTHENT:
            irq_en = 0x12;
            wait_irq = 0x10;
            break;
        case PCD_TRANSCEIVE:
            irq_en = 0x77;
            wait_irq = 0x30;
            break;
        default:
            break;
    }
    (void) irq_en;  /* interrupt-enable bits for ComIEnReg; this driver polls instead */
    
    rfid_write_register(REG_COM_IRQ, 0x7F);    // Clear all interrupt flags
    rfid_clear_bit_mask(REG_FIFO_LEVEL, 0x80); // Flush FIFO
    rfid_write_register(REG_COMMAND, PCD_IDLE); // Stop current command
    
    // Write data to FIFO
    for (i = 0; i < send_len; i++) {
        rfid_write_register(REG_FIFO_DATA, send_data[i]);
    }
    
    // Execute command
    rfid_write_register(REG_COMMAND, command);
    
    if (command == PCD_TRANSCEIVE) {
        rfid_set_bit_mask(REG_BIT_FRAMING, 0x80);  // Start transmission
    }
    
    // Wait for command completion
    i = 2000;
    do {
        n = rfid_read_register(REG_COM_IRQ);
        i--;
    } while ((i != 0) && !(n & 0x01) && !(n & wait_irq));
    
    rfid_clear_bit_mask(REG_BIT_FRAMING, 0x80);
    
    if (i == 0) {
        return RFID_TIMEOUT;
    }
    
    // Check for errors
    uint8_t error = rfid_read_register(REG_ERROR);
    if (error & 0x1B) {  // BufferOvfl, ParityErr, ProtocolErr, CollErr
        return RFID_ERROR;
    }
    
    // Read received data
    if (recv_data && recv_len) {
        n = rfid_read_register(REG_FIFO_LEVEL);
        *recv_len = n;
        for (i = 0; i < n; i++) {
            recv_data[i] = rfid_read_register(REG_FIFO_DATA);
        }
    }
    
    return RFID_OK;
}

// ========== Public Functions ==========

void rfid_init(void) {
    // Initialize SPI
    spi_init(spi0, 1000 * 1000);  // 1 MHz
    gpio_set_function(RFID_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(RFID_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(RFID_MISO_PIN, GPIO_FUNC_SPI);
    
    // Initialize CS Pin
    gpio_init(RFID_CS_PIN);
    gpio_set_dir(RFID_CS_PIN, GPIO_OUT);
    gpio_put(RFID_CS_PIN, 1);  // Deselect
    
    // Initialize RST Pin
    gpio_init(RFID_RST_PIN);
    gpio_set_dir(RFID_RST_PIN, GPIO_OUT);
    
    // Hardware reset
    gpio_put(RFID_RST_PIN, 0);
    sleep_ms(10);
    gpio_put(RFID_RST_PIN, 1);
    sleep_ms(50);
    
    // Soft reset
    rfid_reset();
    
    // Configure MFRC522
    rfid_write_register(0x2A, 0x8D);  // Timer settings
    rfid_write_register(0x2B, 0x3E);
    rfid_write_register(0x2D, 30);    // Timer reload value
    rfid_write_register(0x2C, 0);
    rfid_write_register(REG_TX_ASK, 0x40);  // Force 100% ASK modulation
    rfid_write_register(REG_MODE, 0x3D);    // CRC preset 0x6363
    
    // Turn on antenna
    rfid_antenna_on();
}

void rfid_reset(void) {
    rfid_write_register(REG_COMMAND, PCD_RESETPHASE);
    sleep_ms(50);
}

void rfid_antenna_on(void) {
    uint8_t temp = rfid_read_register(REG_TX_CONTROL);
    if (!(temp & 0x03)) {
        rfid_write_register(REG_TX_CONTROL, temp | 0x03);
    }
}

void rfid_antenna_off(void) {
    rfid_clear_bit_mask(REG_TX_CONTROL, 0x03);
}

bool rfid_check_version(void) {
    uint8_t version = rfid_get_version();
    // Valid versions for MFRC522: 0x91, 0x92
    return (version == 0x91 || version == 0x92);
}

uint8_t rfid_get_version(void) {
    return rfid_read_register(REG_VERSION);
}

rfid_status_t rfid_is_card_present(void) {
    uint8_t buffer[2];
    uint16_t buffer_len;
    
    rfid_write_register(REG_BIT_FRAMING, 0x07);  // Transmit last 7 bits
    buffer[0] = PICC_REQIDL;  // Request Idle cards
    
    rfid_status_t status = rfid_communicate(PCD_TRANSCEIVE, buffer, 1, 
                                           buffer, &buffer_len);
    
    // If we got RFID_OK and received 2 bytes (ATQA), a card is present
    if (status == RFID_OK && buffer_len == 2) {
        return RFID_OK;
    }
    
    return RFID_NO_CARD;
}

rfid_status_t rfid_read_card_uid(rfid_uid_t *uid) {
    uint8_t buffer[9];
    uint16_t buffer_len;
    
    if (!uid) return RFID_ERROR;
    
    // Request - wake up the card
    rfid_write_register(REG_BIT_FRAMING, 0x07);
    buffer[0] = PICC_REQIDL;
    rfid_status_t status = rfid_communicate(PCD_TRANSCEIVE, buffer, 1, 
                                           buffer, &buffer_len);
    if (status != RFID_OK) return status;
    
    // Anti-collision - get UID
    buffer[0] = PICC_ANTICOLL;
    buffer[1] = 0x20;
    status = rfid_communicate(PCD_TRANSCEIVE, buffer, 2, buffer, &buffer_len);
    
    if (status == RFID_OK && buffer_len == 5) {
        // Verify BCC (Block Check Character)
        uint8_t bcc = 0;
        for (int i = 0; i < 4; i++) {
            bcc ^= buffer[i];
        }
        
        if (bcc != buffer[4]) {
            return RFID_ERROR;
        }
        
        // Copy UID
        uid->size = 4;
        for (int i = 0; i < 4; i++) {
            uid->uid[i] = buffer[i];
        }
        uid->sak = 0;
        
        return RFID_OK;
    }
    
    return RFID_ERROR;
}

void rfid_uid_to_string(rfid_uid_t *uid, char *str_buffer) {
    if (!uid || !str_buffer) return;
    
    for (int i = 0; i < uid->size; i++) {
        sprintf(str_buffer + (i * 3), "%02X ", uid->uid[i]);
    }
    str_buffer[uid->size * 3 - 1] = '\0';  // Remove trailing space
}