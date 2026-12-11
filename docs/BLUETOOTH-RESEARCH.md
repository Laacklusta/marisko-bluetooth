# Stock Bluetooth recovery notes

## Goal

Add the smallest possible change to this Marisko fork to restore the SP-1's existing stock Bluetooth headphone-output behavior. Preserve the factory firmware on the CYBT-353027-02 module. Do not erase, replace, reflash, or independently program that module.

Keep Marisko's existing audio decoder, eMMC, codec initialization, USB/ROMe protocol, and playback timing unchanged unless hardware evidence proves a change is required.

## Hardware facts

- The SP-1 uses an nRF52840 plus a separate Infineon CYBT-353027-02 Bluetooth module (CYW20706 family).
- The Bluetooth module is connected to the nRF over UART and also receives audio over the shared I2S bus.
- Community SP-1 hardware references identify UART1 as TX=P1.02, RX=P1.04, RTS=P1.01, CTS=P1.03, with module reset on P0.10 (active-low).
- The current Marisko board DTS configures I2S output on SDOUT=P1.09, BCLK=P0.12, LRCLK=P0.11. The SP-1 hardware wiki says the Bluetooth module also receives audio via I2S.
- The stock SP-1 is known to support Bluetooth headphone output. The exact A2DP role, module command protocol, startup behavior, and audio-routing details still need to be established from stock behavior or a trustworthy capture before implementation.

## Previous Marisko attempt

Marisko v0.7.0 added:
- UART1 at 115200 baud with RTS/CTS.
- A bluetooth.c helper that sent two assumed WICED-HCI DEVICE-group commands: SET_PAIRING_MODE (0x0009) and INQUIRY (0x0007).
- A long-hold gesture on volume-up + volume-down to trigger those commands.

The attempt was not a working Bluetooth implementation:
- Commands were transmitted fire-and-forget; no module response/event parser was present in the initial code.
- The opcode assumptions were not confirmed against UART traffic from the SP-1's factory module firmware.
- The gesture's ability to represent both volume buttons on the analog ladder was itself unverified.
- The v0.7.1 release reverted the feature after several hardware attempts failed to complete pairing. Its release notes say the root cause was not isolated without a logic-analyzer capture.

Do not simply restore v0.7.0 as-is or treat its comments as proof that the commands are correct.

## Safe implementation plan

1. Preserve this fork's current Marisko baseline and build it unchanged.
2. Establish stock behavior and the exact host-to-module UART exchange, ideally by capturing the stock device while triggering Bluetooth pairing and connecting headphones.
3. Confirm the UART framing, baud, flow-control behavior, packet format, accepted commands, response/event format, and any required module wake/reset sequence.
4. Confirm whether the stock module already routes the existing I2S stream to A2DP when connected. If so, do not touch the audio engine or codec path.
5. Implement only the minimum host-side UART state machine and user gesture needed to reproduce the stock behavior. Parse and validate module responses; do not display a success indication merely because bytes were transmitted.
6. Keep Bluetooth optional and non-blocking. Failure to initialize or connect must never prevent local speaker/headphone playback, USB/ROMe access, or recovery.
7. Build and inspect the exact commit's artifact before asking for hardware testing. Hardware pairing and sustained audio output must still be verified by the user.

## Explicit non-goals

- No custom firmware image for the CYBT module.
- No changes to Marisko's ADPCM decoder, eMMC driver, codec setup, or audio feed thread as a speculative Bluetooth fix.
- No new A2DP stack on the nRF52840.
- No guessed HCI opcodes or blind command transmission.

## New protocol evidence (feldd project)

The public feldd SP-1 firmware repository documents real-hardware work on this exact CYBT-353027-02 module:

- It identifies the nRF-to-module transport as Infineon WICED / AIROC HCI-Control over UART.
- It reports that the factory module app responds to the WICED HCI-Control DEVICE command group, while an LE-group probe receives no response.
- Its private command group 0xF0 belongs to feldd's replacement module app. It is not a command group that can be assumed to exist in the factory module firmware.
- feldd's BLE features require replacing the module app. That entire path is out of scope for this fork.

This narrows the investigation to the factory app's supported Classic/DEVICE command interface. It does not yet establish the exact command sequence needed to make the factory app discoverable, pair, connect, or route audio. Do not copy feldd's custom 0xF0 protocol or module-flashing path into this fork.

Reference: https://github.com/ryanmgilmore/feldd-sp1-firmware/tree/main/bluetooth

## Implementation guardrail

Keep this change host-side only: preserve the CYBT factory image, Marisko audio engine, codec, eMMC, and ROMe behavior. Do not restore the failed v0.7.0 fire-and-forget commands. Before adding command bytes, establish the exact factory DEVICE-group request/response sequence from source or a stock UART capture. Bluetooth must remain optional and non-blocking.


## Official AIROC protocol details (Infineon document 002-16618)

The official AIROC HCI UART Control Protocol guide confirms the framing used by the CYW207xx family:

```
byte 0: 0x19       HCI_WICED_PKT
byte 1: command code (low byte)
byte 2: group code (DEVICE = 0x00)
byte 3: payload length (low byte)
byte 4: payload length (high byte)
byte 5+: payload
```

The official DEVICE command definitions confirm:

- `0x09` Set Pairing Mode: one payload byte; `01` means pairable and `00` means not pairable.
- `0x08` Set Visibility: two payload bytes for discoverability and connectability. The published guide's table has an apparent wording inconsistency: its first parameter description says “cancel/start inquiry” despite the section describing visibility. Do not guess this field's semantics or transmit it until checked against the CYW20706 SDK header/source or a known-good stock capture.
- Both commands report acceptance/rejection through the DEVICE Command Status event; a successful UART write is not proof the command worked.
- DEVICE event `0x05` is Device Started; DEVICE event `0x08` is Pairing Completed. Pairing Completed includes a result byte (zero is success).

This makes the old v0.7.0 pairing-mode opcode assumption substantially better supported, but does not prove that the TE factory application implements the generic command unchanged. The factory app's documented response to the DEVICE group is encouraging, not a substitute for checking the actual response.

References:
- Infineon, *AIROC HCI UART Control Protocol*, document 002-16618 Rev. J (2021-11-30), sections 4, 5.1.7–5.1.8, 6.1.1, 6.1.5, and 6.1.8: https://www.infineon.com/assets/row/public/documents/30/96/infineon-airoc-hci-uart-control-protocol-modustoolbox.pdf-software-en.pdf
- Infineon public protocol header: https://github.com/Infineon/btsdk-include/blob/master/hci_control_api.h

## Current implementation status

No Bluetooth firmware code has been changed yet. The current branch remains the Marisko v0.8.0 baseline plus this research note. The v0.7.0 implementation is not being copied: it has no response parser, and its UART setup/pin assumptions and gesture were not validated on this firmware baseline.

The next safe source change is a receive-only diagnostic on the nRF UART, with bounded buffering and a USB-readable report. It must not reset the CYBT module, send commands, change I2S/codec setup, or block the playback/UI threads. Only after its actual startup/event frames are understood should the host send the documented pairing-mode command and parse the matching Command Status event.

A reproducible baseline build is still required before this diagnostic is added. Use the exact commands and patches in `BUILDING.md`; do not use a generic upstream Zephyr image or omit either local Zephyr patch.


### Important correction: inquiry is not headphone pairing

The standard DEVICE `INQUIRY (0x07)` command starts or cancels a Bluetooth inquiry procedure. Its documented event is an Inquiry Result containing the address/class/RSSI of a *remote discoverable peer*. That is a scan initiated by the SP-1; it is not the operation that makes the SP-1 visible to headphones.

For the intended SP-1-to-headphones use case, the SP-1 must be connectable/discoverable and pairable so the headphones can find and connect to it. Therefore the old v0.7.0 sequence of pairing-mode plus INQUIRY is not an adequate implementation of headphone pairing and may be the wrong direction of discovery. The relevant standard controls are Set Visibility plus Set Pairing Mode, with command status parsed for both. Set Visibility's parameter table ambiguity must be resolved before using it.


## Set Visibility payload resolved from official CYW207xx sample source

The Rev. K protocol PDF still contains a copy/paste error in Table 8: the first Set Visibility parameter is labeled with Inquiry behavior. The official Infineon BT SDK sample implementation resolves it unambiguously:

- The UART dispatcher calls `hci_control_handle_set_visibility(p_data[0], p_data[1])`.
- The handler's arguments are explicitly named `discoverability` and `connectability`.
- It rejects values above 1 and rejects discoverable-but-not-connectable.
- It maps byte 0 to `BTM_GENERAL_DISCOVERABLE` / `BTM_NON_DISCOVERABLE`.
- It maps byte 1 to connectable true/false.
- It sends a Command Status event.

Source: Infineon `Code-Examples-BT-SDK-for-ModusToolbox`, CYW920820EVB-02/apps/demo/watch/watch.c, commit `fb65fbe6fbc0f0daa9b18837354407148d554acc`, functions `hci_control_device_handle_command`, `hci_control_handle_set_visibility`, and `hci_control_handle_set_pairability`:
https://github.com/Infineon/Code-Examples-BT-SDK-for-ModusToolbox/blob/fb65fbe6fbc0f0daa9b18837354407148d554acc/CYW920820EVB-02/apps/demo/watch/watch.c

For the generic AIROC sample, the correct Set Visibility payload for discoverable + connectable is therefore `01 01`; Set Pairing Mode payload `01` enables pairing. This is now source-verified for the generic SDK sample, but remains unverified against TE's customized factory module application. Do not transmit automatically until the branch has a known-good UART transport and response parser.

## UART configuration still unresolved

The current branch's `sp1.dts` and `sp1-pinctrl.dtsi` define I2C and I2S only; there is no `uart1` node/pinctrl declaration in the checked-in board files. Thus `DEVICE_DT_GET(DT_NODELABEL(uart1))` alone is not a valid porting plan. Before enabling the interface, verify the SP-1 nRF pin mapping, UART instance, hardware flow-control wiring, and the module's HCI baud from a CYW20706-specific reference. The generic Infineon sample's `HCI_UART_DEFAULT_BAUD` is target-SDK-defined and must not be assumed to be 115200.


## SP-1 UART instance, pins, and baud: stronger reference found

The feldd SP-1 repository documents the nRF-to-CYBT link as captured on real hardware:

| nRF signal | Pin |
|---|---|
| TX → module RX | P1.02 |
| RX ← module TX | P1.04 |
| RTS | P1.01 |
| CTS | P1.03 |
| module reset, active-low | P0.10 |

It identifies the host interface as **UART0, 115200 8N1, hardware flow control**. Its current `app.overlay` explicitly says the Bluetooth-only overlay enables `&uart0`, with the BT pins kept out of the normal no-Bluetooth image. This corrects the earlier tentative UART1 assumption. The CYW20706 evaluation-board makefile independently shows the non-3-Mbps HCI UART default as 115200.

References:
- feldd, `bluetooth/hardware-and-architecture.md`, commit `b70a3a274b8d5c4b99d6ed1edb9f265d4588d967`: https://github.com/bnjreece/feldd-sp1-firmware/blob/b70a3a274b8d5c4b99d6ed1edb9f265d4588d967/bluetooth/hardware-and-architecture.md
- feldd, `firmware/app/app.overlay`, same commit: https://github.com/bnjreece/feldd-sp1-firmware/blob/b70a3a274b8d5c4b99d6ed1edb9f265d4588d967/firmware/app/app.overlay
- Infineon `TARGET_CYBT-353027-EVAL.mk`: https://github.com/Infineon/TARGET_CYBT-353027-EVAL/blob/5d2c436f92b920a64512848e8117cf43e126d916/CYBT-353027-EVAL.mk

This is enough to design the correct nRF-side UART0 pinctrl, but not proof that TE's factory app accepts the generic Set Visibility and Pairing Mode commands. The current branch's board DTS still has no UART0 pinctrl or enablement.

## Revised minimal implementation sequence

1. Add a Bluetooth-only UART0 overlay (P1.02 TX, P1.04 RX, P1.01 RTS, P1.03 CTS; 115200; hardware flow control). Keep it separate from the base overlay so normal boot/audio/upload behavior is unchanged when Bluetooth support is disabled.
2. Add a small bounded RX parser on UART0. Do not toggle P0.10, reset the module, or send any HCI command at boot. Keep the receive path non-blocking and expose only diagnostic counters/last event through an explicit USB diagnostic request.
3. Once the read-only diagnostic proves framing and response events from the stock module, send the two generic SDK commands for discoverable+connectable (`DEVICE 0x08`, payload `01 01`) and pairable (`DEVICE 0x09`, payload `01`) only on the manual pairing gesture. Require Command Status responses; never equate UART TX with success.
4. Preserve factory module firmware, Marisko audio/I2S, codec, USB/ROMe, eMMC, and local playback.


## Phase 1 implementation committed: receive-only diagnostic

The branch now has a first isolated firmware implementation:

- `app/boards/sp1_nrf52840.overlay` enables the documented SP-1 UART0 wiring at 115200 with RTS/CTS flow control.
- `app/src/bluetooth.c` polls UART0 from a low-priority thread and stores received bytes in a bounded 256-byte ring buffer. Overflow is counted.
- `app/src/bluetooth.h` exposes only readiness and diagnostic-read functions.
- `app/src/usb.c` / `usb.h` add USB command `0x13` (`USB_CMD_BT_DIAG`), returning: ready byte, dropped-byte count (u32 LE), byte count (u16 LE), and up to 64 received UART bytes.
- `main.c` starts the receive monitor. No command bytes are transmitted to the module; no reset GPIO is touched; no audio/I2S/codec/USB upload code was changed.
- `app/CMakeLists.txt` includes the new module.

The receive loop is deliberately low priority and non-blocking. It does not wait for UART data and does not run in the audio feed thread.

A GitHub Actions build workflow was added at `.github/workflows/build.yml`, pinned to the project's documented nRF Connect SDK v3.3.0 toolchain image. It applies both required local Zephyr patches, builds the SP-1 board, strips the bootloader's 0x20000-byte offset exactly as in BUILDING.md, checks the resulting binary fits the app partition, and uploads the ELF and .bin artifacts.

**Verification status:** source changes and workflow are committed, but no Actions run is visible yet and no successful compile artifact has been produced. This phase is not flash-ready. Before the first hardware test, CI must pass and the generated `sp1_firmware.bin` must be inspected. The first device test should use the USB diagnostic command only; it must not send any Bluetooth commands.
