#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Onboard CYBT-353027-02 factory Bluetooth module.
 * UART TX is restricted to validated visibility/pairing control commands. */
void bt_module_init(void);
bool bt_module_ready(void);
uint16_t bt_module_read(uint8_t *dst, uint16_t capacity, uint32_t *dropped);
bool bt_module_send_hci_control(const uint8_t *packet, uint16_t length);
