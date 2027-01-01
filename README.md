# hd60-drivers

Drivers and tools for the **original Elgato Game Capture HD60** (USB `0fd9:005c`).

Not for the HD60 S, HD60 S+, HD60 X or HD60 Pro — those are different devices.

> Status: Linux milestone 1 passed its first Linux hardware test on 2027-01-01
> with a 720p60 source: cold tested-firmware upload, auto 720p60 detection and
> reconfiguration from 1080p, streaming H.264 High 1280×720 59.94 + MP2 48 kHz
> stereo, clean Ctrl+C, and a second run without replugging. Other paths remain
> unverified; see [docs/PLAN.md](docs/PLAN.md) for protocol notes, claim labels
> and the exact verified subset. Windows `hd60.exe` has been tested only in a
> QEMU Windows VM (WinUSB): enumeration, cold firmware upload, input detection,
> streaming and clean shutdown work, but VM captures still show MPEG-TS packet
> loss; see [docs/WINDOWS.md](docs/WINDOWS.md) for the known issue and limitations.

## Goals

1. **Unix support (Linux and macOS)** for the original HD60 via libusb, without a
   kernel extension or Elgato's software at runtime.
2. **A portable userspace Windows app** (libusb + WinUSB) that can be cross-compiled
   from Linux with mingw-w64 if practical, with no installer required.

## Project rules and safety

- Elgato firmware, Elgato installers, binaries and decompiled code are **not** part
  of this repository. Firmware is downloaded/extracted on the user's machine from
  Elgato's own Game Capture HD 2.11.14 package, or supplied as an already-extracted
  `hd60-bridge.bin`.
- **Never write to the card's flash.** Only firmware RAM upload and setup sequences
  documented in the reference projects are replayed.
- This project does not bypass HDCP. HDCP-protected sources produce a black picture
  by design.
- Protocol claims in docs are tagged `[verified]`, `[reference]` or `[guessed]`.
  Nothing is marked verified by this project until tested on hardware here.

## What is implemented

- Portable C11 core: firmware record validation/SHA-256 and `BeddoLibrary.dylib`
  extraction, I²C framing, encoder parameter scrambling/bitrate rewrites, recorded
  1080p60/derived 720p60 init and stop sequences, HDMI input timing/detection
  (`1080p`, `720p60`, `720p50`, `576p50`), session orchestration and clean shutdown.
- Linux/POSIX and Windows libusb layer: enumerate/check the HD60, async bulk-IN
  MPEG-TS streaming on EP `0x82` (64 16 KiB transfers in flight), vendor control
  and bulk firmware upload on EP `0x01`. Capture file writes use a dedicated
  writer thread with a bounded 16 MiB ring buffer; Ctrl+C drains and flushes it,
  and exit stats report write duration, peak buffer use, overflow count, USB
  transfer failures/short transfers and the streaming libusb event-loop gap.
  `tools/ts_check.py` checks TS continuity in raw captures.
- CLI:
  ```text
  hd60 detect
  hd60 firmware extract <BeddoLibrary.dylib|image|-> [-o <hd60-bridge.bin>]
  hd60 capture [--firmware <bin>] -o <out.ts> [--input auto|1080p|720p60|720p50|576p50]
               [--bitrate 1..40000] [--param REG=VALUE] [-v]
  ```
  `--input auto` (default) sets up 1080p, measures the receiver, reconfigures if the
  input is another supported format, and re-measures every 2 s while streaming.
  `--param` is advanced: an invalid encoder value can make the card stop responding
  until it is replugged; power-cycle/replug if that happens.
- Windows platform layer (`src/platform_win32.c`): `SetConsoleCtrlHandler` for
  clean Ctrl+C handling, `%LOCALAPPDATA%` default paths, binary stdin/stdout mode
  for pipes, directory creation, and native Win32 thread/mutex/condition
  primitives for the capture writer. `make windows` cross-compiles `hd60.exe`
  statically with official libusb 1.0.30 (WinUSB backend).
- Host tests (`make test`) use synthetic firmware records, a fake-card transport
  and temporary files only; no real firmware bytes, captures or USB traces are in
  the repo.

macOS shares the POSIX platform code but has not been built or tested here yet.
Windows `hd60.exe` has only been tested in a QEMU VM; its capture path still has
a known packet-loss issue documented in [docs/WINDOWS.md](docs/WINDOWS.md).

## Build and run on Linux

Build dependencies (Debian/Ubuntu names): a C11 compiler, `make`, `pkg-config`, and
`libusb-1.0-0-dev`. The build currently uses the system libusb; nothing is installed
or modified by the agent.

```sh
make            # builds ./hd60
make test       # builds and runs the host-only fake-card tests
make windows    # cross-builds ./hd60.exe (requires x86_64-w64-mingw32-gcc)
```

`make windows` links official libusb 1.0.30 statically from
`../hd60-refs/libusb-1.0.30` by default. The download/extract commands and Windows
test procedure are in [docs/WINDOWS.md](docs/WINDOWS.md); the resulting `.exe`
imports only Windows system DLLs and is untracked.

### Card permissions (one-time, user-run)

The card's `/dev/bus/usb/...` node is normally root-only. The repository includes
the same udev rule as the reference (`udev/70-elgato-hd60.rules`, from `hd60-linux`,
MIT):

```sh
sudo cp udev/70-elgato-hd60.rules /etc/udev/rules.d/70-elgato-hd60.rules
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=usb
# Unplug and replug the HD60 (and use a rear USB port; the card needs USB high speed)
```

If your user already installed this rule for the baseline test, you do not need to
do it again. Do not run the capture program alongside Elgato's software or the
reference daemon; only one program can claim the interface.

### Firmware

Firmware remains on your machine and is never committed. The tested image is 30,975
bytes / 1477 records, SHA-256
`285bae6c7313fe12be513ca6c7a1c6790eb0ff8071a8e306170987004d941ebb`.
If you already have `~/.local/share/hd60/hd60-bridge.bin`, the commands below use it
directly. Otherwise extract it from the `BeddoLibrary.dylib` inside Elgato Game
Capture HD 2.11.14 (macOS package):

```sh
./hd60 firmware extract "/path/to/Game Capture HD.app/Contents/Frameworks/BeddoLibrary.dylib" \
  -o "$HOME/.local/share/hd60/hd60-bridge.bin"
```

The extractor also accepts an already-extracted wire image (or `-` for stdin) and
prints whether the SHA-256 matches the tested image. An untested but structurally
valid image is written with a warning; capture also warns if the image differs.
Choose a different `--firmware PATH` if you keep the image elsewhere.

### Hardware test with a 720p60 source

The source used for the 2027-01-01 baseline is HDMI 720p60. Run from the repo root
(the agent cannot see video):

```sh
# 1. Read-only: no upload, no state changes. Shows speed, interface, endpoints and
#    whether the bridge firmware is already answering request 0x02.
./hd60 detect

# 2. Record raw MPEG-TS. Wait ~10 s, then press Ctrl+C once; it should shut the
#    card down cleanly and exit 0.
mkdir -p "$HOME/hd60-captures"
./hd60 capture --firmware "$HOME/.local/share/hd60/hd60-bridge.bin" \
  -o "$HOME/hd60-captures/ours.ts" -v

# 3. Inspect the capture (expect H.264 High, 1280x720 at ~59.94 fps, MPEG-1
#    Layer II / MP2 audio at 48 kHz stereo, and a growing file ~12 MB per 10 s).
ffprobe -v error -show_entries stream=codec_name,profile,width,height,r_frame_rate,sample_rate,channels \
  -of default=nw=1 "$HOME/hd60-captures/ours.ts"
ls -lh "$HOME/hd60-captures/ours.ts"

# 4. Run a second capture without replugging, to check the clean-shutdown path.
./hd60 capture --firmware "$HOME/.local/share/hd60/hd60-bridge.bin" \
  -o "$HOME/hd60-captures/ours2.ts" -v
```

`--input 720p60` skips auto-detection and configures the 720p60 timing directly;
the default `auto` exercises measurement and reconfiguration from the initial
1080p setup. If `detect` says the bridge firmware is already running from an earlier
session, capture will skip the upload; to test a cold firmware upload, fully
power-cycle/replug the card first so `detect` reports it is not running. Baseline
expected `ffprobe` output for this 720p60 source was H.264 High 1280x720 59.94 fps
plus MP2 48 kHz stereo; a 1080p source should show 1920x1080 59.94 fps instead.

Recorded values are the default bitrate; `--bitrate KBPS` applies Elgato's
documented rate-control rewrite and `--param REG=VALUE` overrides individual
encoder registers (advanced, risky).

Known capture-end artifact: `ffmpeg -v error -i capture.ts -f null -` reports one
H.264 decode error at the end of both M1 captures and the earlier reference-driver
capture. Removing the last H.264 access unit makes each video stream decode with
zero errors, so this is likely truncation of the final frame when capture stops,
not dropped USB data mid-stream. No fix is applied yet. `ffprobe`/`ffplay` still
report and play the stream normally.

## Host tests

`make test` covers SHA-256, I²C framing, parameter encode/decode and bitrate
rewrites, firmware parsing/rejection/SHA/extraction, input timing/detection
(including the 576p50 signature `0xb0c3`), boot/init/stop/shutdown replay and error
steps, auto input reconfiguration (initial and periodic during streaming), clean
Ctrl+C and sink-close shutdown, source-error handling, and source stop callbacks.
Everything runs against synthetic data, a fake transport and temporary files.
The Windows platform code is compile-checked by `make windows` and has been tested
only in a QEMU Windows VM; capture packet loss remains a known issue documented in
[docs/WINDOWS.md](docs/WINDOWS.md).

## Reference work and license

This repository builds on and studies two MIT-licensed projects:

- [fbritoferreira/hd60-macos](https://github.com/fbritoferreira/hd60-macos) —
  userspace libusb driver, USB protocol, firmware upload and init sequences.
- [adorabledev/hd60-linux](https://github.com/adorabledev/hd60-linux) — Linux
  daemon/recorder, protocol and hardware notes, input detection, firmware
  extraction, fake-card test model.

Both in turn credit
[tolga9009/elgato-gchd](https://github.com/tolga9009/elgato-gchd) for register-level
groundwork. See [docs/PLAN.md](docs/PLAN.md) for details and
[THIRD_PARTY/README.md](THIRD_PARTY/README.md) for the copied MIT license texts.
`src/init_seq.c` is generated from the reference-derived sequence data and keeps
its attribution header. The Windows build statically links the official libusb
1.0.30 release (LGPL-2.1-or-later), downloaded outside this repository; libusb is
not committed here.

Not affiliated with or endorsed by Elgato or Corsair. "Elgato" and "Game Capture
HD60" are trademarks of their respective owners.

## AI assistance

Documentation and code in this repository are developed with AI assistance using
OpenCode (DeepSeek model). Review and test on real hardware before relying on it.
The user performs all hardware tests and Windows verification.

## License

MIT — see [LICENSE](LICENSE). Elgato's firmware is not covered by this license and
is not distributed here. Reference project notices are in [THIRD_PARTY/](THIRD_PARTY/).
