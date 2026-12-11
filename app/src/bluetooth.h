#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Onboard CYBT-353027-02 factory Bluetooth module.
 * This phase only listens; it never resets or sends commands to the module. */
void bt_module_init(void);
bool bt_module_ready(void);
uint16_t bt_module_read(uint8_t *dst, uint16_t capacity, uint32_t *dropped);
bool bt_module_send_hci_control(const uint8_t *packet, uint16_t length);
