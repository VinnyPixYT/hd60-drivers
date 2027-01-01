# hd60-drivers

Drivers and tools for the **original Elgato Game Capture HD60** (USB `0fd9:005c`).

Not for the HD60 S, HD60 S+, HD60 X or HD60 Pro — those are different devices.

> Status: planning stage. There is no driver code yet; see
> [docs/PLAN.md](docs/PLAN.md) for the protocol notes, reuse analysis and first
> milestone plan.

## Goals

1. **Unix support (Linux and macOS)** for the original HD60 via libusb, without a
   kernel extension or Elgato's software at runtime.
2. **A portable userspace Windows app** (libusb + WinUSB) that can be cross-compiled
   from Linux with mingw-w64 if practical, with no installer required.

## Project rules and safety

- Elgato firmware, Elgato installers, binaries and decompiled code are **not** part
  of this repository. Firmware is downloaded and extracted on the user's machine
  from Elgato's own Game Capture HD 2.11.14 package.
- **Never write to the card's flash.** Only firmware RAM upload and setup sequences
  documented in the reference projects are replayed.
- This project does not bypass HDCP. HDCP-protected sources produce a black picture
  by design.
- Protocol claims in docs are tagged `[verified]`, `[reference]` or `[guessed]`.
  Nothing is marked verified by this project until tested on hardware here.

## Reference work

This repository builds on and studies two MIT-licensed projects:

- [fbritoferreira/hd60-macos](https://github.com/fbritoferreira/hd60-macos) —
  userspace libusb driver, USB protocol, firmware upload and init sequences.
- [adorabledev/hd60-linux](https://github.com/adorabledev/hd60-linux) — Linux
  daemon/recorder, protocol and hardware notes, input detection, firmware
  extraction.

Both in turn credit
[tolga9009/elgato-gchd](https://github.com/tolga9009/elgato-gchd) for register-level
groundwork. See [docs/PLAN.md](docs/PLAN.md) for details and license notes.

Not affiliated with or endorsed by Elgato or Corsair. "Elgato" and "Game Capture
HD60" are trademarks of their respective owners.

## AI assistance

Documentation and code in this repository are developed with AI assistance using
OpenCode (DeepSeek model). Review and test on real hardware before relying on it.
The user performs all hardware tests and Windows verification.

## License

MIT — see [LICENSE](LICENSE). Elgato's firmware is not covered by this license and
is not distributed here.
