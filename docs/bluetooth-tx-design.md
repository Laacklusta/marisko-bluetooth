# Bounded Bluetooth UART transmit

The factory Bluetooth module is controlled by the nRF52840 over UART0 at
115200 baud. The SP-1 pin mapping is TX=P1.02 and RX=P1.04.

The first hardware TX test with RTS/CTS enabled accepted the command into the
firmware queue, but the UARTE reported a timeout with zero bytes sent
(`UART_TX_ABORTED`, `-ETIMEDOUT`). That result is consistent with a CTS
gating problem, but does not prove the electrical CTS level is the cause.

The current diagnostic build therefore temporarily removes RTS/CTS from the
UART pinctrl and disables `hw-flow-control`. This is a controlled comparison:
the same short allowlisted WICED-HCI packet is sent at 115200 baud, but TX is no
longer gated by CTS. The module reset pin remains untouched. If this build
transmits bytes, the next step is to investigate the CTS signal/wiring and
restore hardware flow control correctly; this temporary configuration is not
a final Bluetooth transport design.

The UART transmit worker uses Zephyr's asynchronous UART API. Each short
allowlisted WICED-HCI control packet is submitted with a 100 ms timeout. The
worker waits for a completion/abort callback with a separate bounded guard;
it never calls blocking `uart_poll_out()`.

A failed transfer produces an aborted TX event rather than permanently
blocking the USB command path or worker queue. A missing completion callback
is treated as a contained Bluetooth TX fault. The active DMA source buffer is
static so it remains valid even if a driver callback is unexpectedly lost.

RX now uses the UARTE asynchronous API as well. The driver explicitly
returns `-ENOTSUP` from `uart_poll_in()` once its asynchronous callback state
is active, so a polling RX worker cannot receive module responses in this
configuration. Two static 64-byte DMA buffers are alternated through
`UART_RX_BUF_REQUEST`; received spans are copied into the existing 256-byte
ring buffer. UART TX counters are exposed through the read-only USB diagnostic
command documented in [stock-bluetooth-debug.md](stock-bluetooth-debug.md).

This change does not toggle the module reset pin, program the CYBT module, or
change its factory firmware. The Bluetooth control allowlist, audio engine,
eMMC and USB/ROMe upload path remain intact.
