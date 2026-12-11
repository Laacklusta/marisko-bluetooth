# Bounded Bluetooth UART transmit

The factory Bluetooth module is controlled by the nRF52840 over UART0 at
115200 baud with RTS/CTS hardware flow control.

The UART transmit worker uses Zephyr's asynchronous UART API. Each short
allowlisted WICED-HCI control packet is submitted with a 100 ms hardware-flow
control timeout. The worker waits for a completion/abort callback with a
separate bounded guard; it never calls blocking `uart_poll_out()`.

A CTS stall therefore produces an aborted TX event rather than permanently
blocking the USB command path or the worker queue. A missing completion callback
is treated as a contained Bluetooth TX fault. The active DMA source buffer is
static so it remains valid even if a driver callback is unexpectedly lost.

The existing polling RX thread remains in place; Zephyr permits the polling API
to be used alongside the asynchronous API. UART TX counters are exposed through
the read-only USB diagnostic command documented in
[stock-bluetooth-debug.md](stock-bluetooth-debug.md). The diagnostic also records
how many bytes the most recent TX callback reports as sent, so a CTS timeout can
be distinguished from a partial packet transfer.

This change does not toggle the module reset pin, program the CYBT module, or
change the module's factory firmware. The Bluetooth control allowlist, audio
engine, eMMC and USB/ROMe upload path remain intact.
