# Stock Bluetooth TX diagnostics

The nRF52840 controls the onboard factory CYBT-353027-02 module over UART0.
The module firmware and reset line are intentionally left untouched.

USB CDC commands use the existing five-byte frame header:
`[command:1][payload_length:4 little-endian][payload]`.

## Read-only TX diagnostics

Command `0x15` has no payload. Its response is the normal five-byte USB response
header followed by 25 bytes:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 1 | TX state: 0 idle, 1 queued, 2 active, 3 completed, 4 aborted, 5 error/fault |
| 1 | 4 | Packets accepted into the TX queue |
| 5 | 4 | UART_TX_DONE events |
| 9 | 4 | UART_TX_ABORTED events |
| 13 | 4 | TX errors |
| 17 | 4 | Number of bytes sent by the most recent TX event |
| 21 | 4 | Last errno, signed 32-bit |

All multi-byte fields are little-endian. These counters describe the nRF UART
transport only; they do not prove that the Bluetooth module accepted a WICED-HCI
command or that a remote device paired.

## Safety

Only the existing allowlisted DEVICE visibility and pairing controls can be sent.
The factory Bluetooth module firmware, module reset pin, audio engine, eMMC and
USB/ROMe upload path are not modified by these diagnostics.
