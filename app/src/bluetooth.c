#include "bluetooth.h"

#include <string.h>
#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>

#define BT_RX_RING_SIZE 256
#define BT_RX_DMA_BUF_SIZE 64
#define BT_TX_THREAD_STACK 768
#define BT_TX_PACKET_MAX 7
#define BT_TX_QUEUE_DEPTH 2
#define BT_TX_TIMEOUT_US 100000
#define BT_TX_EVENT_GUARD_MS 250
#define BT_TX_ABORT_GUARD_MS 50

RING_BUF_DECLARE(s_bt_rx, BT_RX_RING_SIZE);

static const struct device *s_bt_uart;
static volatile uint32_t s_bt_dropped;
static uint8_t s_bt_rx_dma[2][BT_RX_DMA_BUF_SIZE];
static uint8_t s_bt_rx_next_buf = 1;
static volatile uint32_t s_bt_tx_queued;
static volatile uint32_t s_bt_tx_completed;
static volatile uint32_t s_bt_tx_aborted;
static volatile uint32_t s_bt_tx_errors;
static volatile uint32_t s_bt_tx_last_sent;
static volatile uint8_t s_bt_tx_state; /* 0 idle, 1 queued, 2 active, 3 done, 4 aborted, 5 fault */
static volatile int32_t s_bt_tx_last_errno;
static volatile uint8_t s_bt_tx_callback_result; /* 1 done, 2 aborted */
static volatile bool s_bt_tx_faulted;
static uint8_t s_bt_tx_active[BT_TX_PACKET_MAX];
K_SEM_DEFINE(s_bt_tx_done, 0, 1);

typedef struct {
	uint8_t length;
	uint8_t data[BT_TX_PACKET_MAX];
} bt_tx_message_t;

K_MSGQ_DEFINE(s_bt_tx_queue, sizeof(bt_tx_message_t), BT_TX_QUEUE_DEPTH, 4);

K_THREAD_STACK_DEFINE(s_bt_tx_stack, BT_TX_THREAD_STACK);
static struct k_thread s_bt_tx_thread;

/* The nRF UARTE async API provides a hardware-flow-control-aware timeout.
 * Unlike uart_poll_out(), it never blocks this worker waiting for CTS. */
static void bt_uart_callback(const struct device *dev, struct uart_event *evt,
			     void *user_data)
{
	ARG_UNUSED(user_data);

	if (evt->type == UART_RX_RDY) {
		const uint8_t *data = evt->data.rx.buf + evt->data.rx.offset;
		size_t stored = ring_buf_put(&s_bt_rx, data, evt->data.rx.len);
		s_bt_dropped += (uint32_t)(evt->data.rx.len - stored);
	} else if (evt->type == UART_RX_BUF_REQUEST) {
		/* The UARTE driver needs the next DMA buffer before the active one
		 * fills. Alternate two static RAM buffers for gap-free reception. */
		if (uart_rx_buf_rsp(dev, s_bt_rx_dma[s_bt_rx_next_buf],
				    sizeof(s_bt_rx_dma[0])) == 0) {
			s_bt_rx_next_buf ^= 1u;
		}
	} else if (evt->type == UART_TX_DONE) {
		s_bt_tx_last_sent = (uint32_t)evt->data.tx.len;
		s_bt_tx_callback_result = 1;
		k_sem_give(&s_bt_tx_done);
	} else if (evt->type == UART_TX_ABORTED) {
		s_bt_tx_last_sent = (uint32_t)evt->data.tx.len;
		s_bt_tx_callback_result = 2;
		k_sem_give(&s_bt_tx_done);
	}
}

static void bt_tx_main(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	bt_tx_message_t message;
	for (;;) {
		if (k_msgq_get(&s_bt_tx_queue, &message, K_FOREVER) != 0)
			continue;

		if (s_bt_tx_faulted) {
			s_bt_tx_errors++;
			s_bt_tx_state = 5;
			continue;
		}

		/* Keep the DMA source in static RAM even if a driver callback is
		 * unexpectedly lost; never leave EasyDMA pointing into a reused stack. */
		memcpy(s_bt_tx_active, message.data, message.length);
		k_sem_reset(&s_bt_tx_done);
		s_bt_tx_callback_result = 0;
		int err = uart_tx(s_bt_uart, s_bt_tx_active, message.length,
				  BT_TX_TIMEOUT_US);
		if (err != 0) {
			s_bt_tx_last_errno = err;
			s_bt_tx_errors++;
			s_bt_tx_state = 5;
			continue;
		}

		s_bt_tx_state = 2;
		if (k_sem_take(&s_bt_tx_done, K_MSEC(BT_TX_EVENT_GUARD_MS)) != 0) {
			/* A timeout and UART callback can race at the semaphore boundary.
			 * Check the callback result before aborting; if no event has arrived,
			 * request abort and then wait for the driver's final event. */
			if (s_bt_tx_callback_result == 0) {
				(void)uart_tx_abort(s_bt_uart);
				if (s_bt_tx_callback_result == 0)
					(void)k_sem_take(&s_bt_tx_done,
							 K_MSEC(BT_TX_ABORT_GUARD_MS));
			}

			/* The callback result is authoritative even if the timeout path
			 * won the semaphore race or uart_tx_abort returned an error. */
			if (s_bt_tx_callback_result == 1) {
				s_bt_tx_completed++;
				s_bt_tx_last_errno = 0;
				s_bt_tx_state = 3;
			} else if (s_bt_tx_callback_result == 2) {
				s_bt_tx_aborted++;
				s_bt_tx_last_errno = -ETIMEDOUT;
				s_bt_tx_state = 4;
			} else {
				/* Do not reuse the transfer buffer without a final callback.
				 * Isolate Bluetooth TX; USB/audio keep running. */
				s_bt_tx_faulted = true;
				s_bt_tx_last_errno = -ETIMEDOUT;
				s_bt_tx_errors++;
				s_bt_tx_state = 5;
			}
			continue;
		}

		if (s_bt_tx_callback_result == 1) {
			s_bt_tx_completed++;
			s_bt_tx_last_errno = 0;
			s_bt_tx_state = 3;
		} else {
			s_bt_tx_aborted++;
			s_bt_tx_last_errno = -ETIMEDOUT;
			s_bt_tx_state = 4;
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

	int callback_err = uart_callback_set(s_bt_uart, bt_uart_callback, NULL);
	if (callback_err != 0) {
		s_bt_tx_last_errno = callback_err;
		s_bt_tx_state = 5;
		s_bt_uart = NULL;
		return;
	}

	/* uart_poll_in() is unsupported once the UARTE async API is enabled.
	 * Receive through the same async driver as TX instead. */
	s_bt_rx_next_buf = 1;
	int rx_err = uart_rx_enable(s_bt_uart, s_bt_rx_dma[0],
				    sizeof(s_bt_rx_dma[0]), SYS_FOREVER_US);
	if (rx_err != 0) {
		s_bt_tx_last_errno = rx_err;
		s_bt_tx_errors++;
	}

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

/* Whitelist only documented DEVICE-group commands: read local BD_ADDR,
 * visibility, and pairing. READ_LOCAL_BDA (0x0F) is read-only and has no
 * payload; its response arrives asynchronously through the RX ring. Queue
 * transmission for a worker: USB ACK confirms queue acceptance, not module
 * acceptance. CTS stalls are bounded by uart_tx timeout. */
bool bt_module_send_hci_control(const uint8_t *packet, uint16_t length)
{
	if (!packet || !bt_module_ready() || length < 5 || length > BT_TX_PACKET_MAX)
		return false;
	if (packet[0] != 0x19 || packet[2] != 0x00)
		return false;

	uint16_t payload_len = (uint16_t)packet[3] | ((uint16_t)packet[4] << 8);
	if ((uint16_t)(payload_len + 5u) != length)
		return false;

	if (packet[1] == 0x0F) {
		/* READ_LOCAL_BDA: read-only DEVICE command, zero-byte payload. */
		if (payload_len != 0)
			return false;
	} else if (packet[1] == 0x08) {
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

	if (s_bt_tx_faulted)
		return false;

	bt_tx_message_t message = { .length = (uint8_t)length };
	memcpy(message.data, packet, length);
	s_bt_tx_state = 1;
	if (k_msgq_put(&s_bt_tx_queue, &message, K_NO_WAIT) != 0) {
		s_bt_tx_last_errno = -ENOSPC;
		s_bt_tx_state = 5;
		return false;
	}
	s_bt_tx_queued++;
	return true;
}

void bt_module_get_tx_diag(bt_tx_diag_t *diag)
{
	if (!diag)
		return;
	diag->state = s_bt_tx_state;
	diag->queued = s_bt_tx_queued;
	diag->completed = s_bt_tx_completed;
	diag->aborted = s_bt_tx_aborted;
	diag->errors = s_bt_tx_errors;
	diag->last_sent = s_bt_tx_last_sent;
	diag->last_errno = s_bt_tx_last_errno;
}
