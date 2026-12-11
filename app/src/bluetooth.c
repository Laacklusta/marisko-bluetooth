#include "bluetooth.h"

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>

#define BT_RX_RING_SIZE 256
#define BT_RX_THREAD_STACK 768
#define BT_TX_THREAD_STACK 768
#define BT_TX_PACKET_MAX 7
#define BT_TX_QUEUE_DEPTH 2

RING_BUF_DECLARE(s_bt_rx, BT_RX_RING_SIZE);

static const struct device *s_bt_uart;
static volatile uint32_t s_bt_dropped;

typedef struct {
	uint8_t length;
	uint8_t data[BT_TX_PACKET_MAX];
} bt_tx_message_t;

K_MSGQ_DEFINE(s_bt_tx_queue, sizeof(bt_tx_message_t), BT_TX_QUEUE_DEPTH, 4);

K_THREAD_STACK_DEFINE(s_bt_rx_stack, BT_RX_THREAD_STACK);
static struct k_thread s_bt_rx_thread;
K_THREAD_STACK_DEFINE(s_bt_tx_stack, BT_TX_THREAD_STACK);
static struct k_thread s_bt_tx_thread;

static void bt_rx_main(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	for (;;) {
		uint8_t byte;
		if (s_bt_uart && device_is_ready(s_bt_uart)) {
			while (uart_poll_in(s_bt_uart, &byte) == 0) {
				if (ring_buf_put(&s_bt_rx, &byte, 1) != 1)
					s_bt_dropped++;
			}
		}
		k_msleep(2);
	}
}

/* UART polling TX can block indefinitely while hardware CTS is deasserted.
 * Keep it off the USB command thread so a missing module handshake can never
 * suppress the host ACK or stall normal USB/ROMe service. */
static void bt_tx_main(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	bt_tx_message_t message;
	for (;;) {
		if (k_msgq_get(&s_bt_tx_queue, &message, K_FOREVER) == 0) {
			for (uint8_t i = 0; i < message.length; i++)
				uart_poll_out(s_bt_uart, message.data[i]);
		}
	}
}

void bt_module_init(void)
{
	s_bt_uart = DEVICE_DT_GET(DT_NODELABEL(uart0));
	if (!device_is_ready(s_bt_uart)) {
		s_bt_uart = NULL;
		return;
	}

	k_thread_create(&s_bt_rx_thread, s_bt_rx_stack,
			K_THREAD_STACK_SIZEOF(s_bt_rx_stack),
			bt_rx_main, NULL, NULL, NULL,
			K_PRIO_PREEMPT(12), 0, K_NO_WAIT);
	k_thread_name_set(&s_bt_rx_thread, "bt-rx");

	k_thread_create(&s_bt_tx_thread, s_bt_tx_stack,
			K_THREAD_STACK_SIZEOF(s_bt_tx_stack),
			bt_tx_main, NULL, NULL, NULL,
			K_PRIO_PREEMPT(13), 0, K_NO_WAIT);
	k_thread_name_set(&s_bt_tx_thread, "bt-tx");
}

bool bt_module_ready(void)
{
	return s_bt_uart != NULL && device_is_ready(s_bt_uart);
}

uint16_t bt_module_read(uint8_t *dst, uint16_t capacity, uint32_t *dropped)
{
	if (dropped)
		*dropped = s_bt_dropped;
	if (!dst || capacity == 0 || !bt_module_ready())
		return 0;
	return (uint16_t)ring_buf_get(&s_bt_rx, dst, capacity);
}

/* Whitelist only the documented DEVICE visibility/pairing controls. Queue
 * transmission for a worker: USB ACK confirms queue acceptance, not UART
 * completion or module acceptance. A stalled CTS can block only that worker. */
bool bt_module_send_hci_control(const uint8_t *packet, uint16_t length)
{
	if (!packet || !bt_module_ready() || length < 6 || length > BT_TX_PACKET_MAX)
		return false;
	if (packet[0] != 0x19 || packet[2] != 0x00)
		return false;

	uint16_t payload_len = (uint16_t)packet[3] | ((uint16_t)packet[4] << 8);
	if ((uint16_t)(payload_len + 5u) != length)
		return false;

	if (packet[1] == 0x08) {
		if (payload_len != 2)
			return false;
		if (!((packet[5] == 0 && packet[6] == 0) ||
		      (packet[5] == 1 && packet[6] == 1)))
			return false;
	} else if (packet[1] == 0x09) {
		if (payload_len != 1 || packet[5] > 1)
			return false;
	} else {
		return false;
	}

	bt_tx_message_t message = { .length = (uint8_t)length };
	memcpy(message.data, packet, length);
	return k_msgq_put(&s_bt_tx_queue, &message, K_NO_WAIT) == 0;
}
