#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Onboard CYBT-353027-02 factory Bluetooth module.
 * UART TX is restricted to read-only identity and validated DEVICE controls. */
typedef struct {
	uint8_t state;
	uint32_t queued;
	uint32_t completed;
	uint32_t aborted;
	uint32_t errors;
	uint32_t last_sent;
	int32_t last_errno;
} bt_tx_diag_t;
void bt_module_init(void);
bool bt_module_ready(void);
uint16_t bt_module_read(uint8_t *dst, uint16_t capacity, uint32_t *dropped);
bool bt_module_send_hci_control(const uint8_t *packet, uint16_t length);
void bt_module_get_tx_diag(bt_tx_diag_t *diag);
