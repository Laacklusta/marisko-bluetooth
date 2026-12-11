# First stock Bluetooth UART diagnostic

This is a **receive-only diagnostic** for the factory CYBT-353027-02 module. It does
not transmit HCI commands to the module, toggle its reset pin, change its firmware,
or touch the audio/I2S path.

## Run on Windows

Close ROMe or any other program using the SP-1 COM port, then from the repository
root run:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\bt-diag.ps1 -Port COM7
```

Replace `COM7` with the SP-1's current COM port.

The script sends the existing USB CDC frame for command `0x13` and reads one reply.
The response fields are:

- `UART device ready`: Zephyr found and initialized UART0. This does **not** prove
  the Bluetooth module itself is responding.
- `RX bytes dropped`: cumulative count of bytes lost because the 256-byte diagnostic
  ring buffer was full.
- `Bytes captured` / `Raw UART RX`: up to 64 bytes drained from the module's UART
  receive buffer.

A zero-byte sample is not, by itself, a failure. The factory module may be quiet until
it has a reason to emit an event. Do not infer pairing state from raw bytes; the next
step is to identify the module's actual response/event framing before sending any
control commands.

## Safety boundary

The current firmware only listens on the factory module UART. Do not use this test
as a reason to send arbitrary serial data or run a module flashing utility. The
factory CYBT module image must remain untouched.


## Bounded USB control bridge

The firmware now also exposes USB command `0x14` for a tightly validated subset
of Infineon WICED DEVICE HCI controls. It accepts only:

- Set Visibility (`0x08`): discoverable+connectable (`01 01`) or both disabled (`00 00`).
- Set Pairing Mode (`0x09`): pairable (`01`) or not pairable (`00`).

It rejects every other HCI command, malformed packet, and payload. This is deliberately
not a raw UART/HCI bridge and does not expose module firmware download or reset
operations. A USB OK response means the packet was sent by the UART API; it does
not mean the module accepted it. The module's own Command Status response must be
captured and decoded separately.

Run the control/receive utility from PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\bt-control.ps1 -Port COM7 -Action Read
powershell -ExecutionPolicy Bypass -File .\tools\bt-control.ps1 -Port COM7 -Action Discoverable
powershell -ExecutionPolicy Bypass -File .\tools\bt-control.ps1 -Port COM7 -Action Pairable
```

Use `Read` first. It only reads buffered UART data. The other actions transmit
the corresponding validated module control. Start with `Discoverable` only after
the read-only test confirms UART readiness; inspect the returned raw bytes before
assuming the factory module accepted the request. Pairable is a separate control.
