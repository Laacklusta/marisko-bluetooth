# Stock Bluetooth TX diagnostics

The nRF52840 controls the onboard factory CYBT-353027-02 module over UART0.
The module firmware and reset line are intentionally left untouched.

USB CDC commands use the existing five-byte frame header:
`[command:1][payload_length:4 little-endian][payload]`.

## Read-only factory-module identity probe

Command `0x14` carries an allowlisted WICED-HCI packet. To query the factory
module's Bluetooth address, send this five-byte packet as its payload:

```text
19 0F 00 00 00
```

This is Infineon's `HCI_CONTROL_COMMAND_READ_LOCAL_BDA` in the DEVICE group.
It has no command payload and does not change visibility, pairing state,
module firmware, or persistent storage. The documented response event is
WICED packet `19 0D 00 06 00`, followed by the six address bytes. Use USB
command `0x13` to drain and inspect raw UART RX bytes after sending it. A
successful UART TX completion alone is not proof of a module response.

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

Only the read-only DEVICE identity query and the existing DEVICE visibility/pairing controls can be sent.
The factory Bluetooth module firmware, module reset pin, audio engine, eMMC and
USB/ROMe upload path are not modified by these diagnostics.
