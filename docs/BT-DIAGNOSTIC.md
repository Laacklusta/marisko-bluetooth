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
