#include "bluetooth.h"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>

#define BT_RX_RING_SIZE 256
#define BT_RX_THREAD_STACK 768

RING_BUF_DECLARE(s_bt_rx, BT_RX_RING_SIZE);

static const struct device *s_bt_uart;
static volatile uint32_t s_bt_dropped;

K_THREAD_STACK_DEFINE(s_bt_rx_stack, BT_RX_THREAD_STACK);
static struct k_thread s_bt_rx_thread;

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

void bt_module_init(void)
{
	s_bt_uart = DEVICE_DT_GET(DT_NODELABEL(uart0));
	if (!device_is_ready(s_bt_uart)) {
		s_bt_uart = NULL;
		return;
	}

	/* RX-only observation. No module reset, no HCI TX, no I2S/codec changes. */
	k_thread_create(&s_bt_rx_thread, s_bt_rx_stack,
			K_THREAD_STACK_SIZEOF(s_bt_rx_stack),
			bt_rx_main, NULL, NULL, NULL,
			K_PRIO_PREEMPT(12), 0, K_NO_WAIT);
	k_thread_name_set(&s_bt_rx_thread, "bt-rx");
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
