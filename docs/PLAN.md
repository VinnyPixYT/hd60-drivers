# HD60 driver plan

Status: planning only. This repository currently contains no driver code.

Target device: the **original Elgato Game Capture HD60**, USB `0fd9:005c`.
This is not the HD60 S, HD60 S+, HD60 X or HD60 Pro; those are different devices
(the S+/X are UVC and need no driver).

## Claim labels

Every protocol claim below is tagged with one of:

- **[verified]** — reproduced on hardware by this project. Nothing has been tagged
  verified yet: no hardware test has been run by this project.
- **[reference]** — taken from prior work (`hd60-macos` and/or `hd60-linux`). Both
  projects report hardware testing on the original HD60; that is their result, not
  ours yet.
- **[guessed]** — not established by either reference; must be tested before relying
  on it.

The references also credit [elgato-gchd](https://github.com/tolga9009/elgato-gchd)
(MIT) for register-level groundwork and the shutdown handshake.

## Prior work and licenses

Cloned read-only for study into `/media/vin/AIO/Projects/hd60-refs/` (outside this repo):

| Project | Commit studied | License | What it provides |
|---|---|---|---|
| [hd60-macos](https://github.com/fbritoferreira/hd60-macos) | `344b704f6075bdbd6bcc3445bfd7ba67bbbc29d4` | MIT, Copyright (c) 2026 Filipe Brito Ferreira | C + libusb userspace driver: firmware upload, recorded init sequences (`src/init_seq.h`), 1080p60/720p60/1080p30 modes, bitrate control, MPEG-TS streaming, clean shutdown, encoder parameter notes, trace/extraction tools. |
| [hd60-linux](https://github.com/adorabledev/hd60-linux) | `967d9fa7381c83743c4d25924741292778f493900b24177f590cb159db531c8f` | MIT, Copyright (c) 2026 adorabledev | Rust + nusb Linux daemon/recorder: protocol and hardware notes, firmware extraction from Elgato's macOS package, derived 720p60/1080p30 sequences, HDMI input timing and detection, fake-card tests, udev rule, release tooling. |

License findings:

- Both projects are **MIT** and permit reuse with copyright and permission notices.
- `hd60-linux` already includes `THIRD_PARTY/hd60-macos-LICENSE` because its init
  sequences are generated from `hd60-macos`. It credits `elgato-gchd` (MIT) as the
  origin of some register knowledge.
- When this project copies code or data from either reference, we will keep the
  original copyright notice in the copied file and add the full MIT texts under
  `THIRD_PARTY/`.
- Elgato firmware is **not** covered by those licenses and is never committed here.

## USB protocol

All items in this section are **[reference]** unless marked otherwise.

### Device and endpoints

USB 2.0 high-speed device, one vendor-specific interface (interface 0), using EP0
vendor control requests plus three bulk endpoints:

| Endpoint | Direction | Use |
|---|---|---|
| EP0 | control | vendor requests (`0x40` OUT / `0xc0` IN) |
| `0x01` | bulk OUT | firmware record upload and the 8-byte start command |
| `0x82` | bulk IN | MPEG-TS stream (H.264 + MPEG-1 Layer II audio) |
| `0x81`, `0x83` | bulk IN | present; unused by the references |

A card that enumerates at USB full speed is not usable; re-plug it into a rear USB
port on the mainboard. Some front-panel hubs fail to enumerate it at all
(**[reference]**, hardware notes in `hd60-linux`).

### Vendor control requests

| Request | Direction | Format | Purpose |
|---|---|---|---|
| `0x02` | IN, 4 bytes, `wValue=0x01a1`, `wIndex=0` | returns 4 bytes | Bridge firmware identity (VID/PID). **Stalls until the bridge firmware is running.** |
| `0x06` | IN, 2 bytes, `wValue=0`, `wIndex=0` | status | `byte[1] & 1` means the I²C engine is ready (`00 01`). Polled before every I²C operation. |
| `0x13` | OUT | `13, addr, 0xC0\|len, 0x10, data[len]` | I²C write. `addr` is the 8-bit I²C address. |
| `0x12` | IN | `wValue = (0xC0\|len) << 8 \| addr`, `wIndex = 0x0010` | I²C read of `len` bytes. |
| `0x0c`, `0x0f`, `0x10` | OUT | request-specific payload | GPIO and bridge setup during the recorded init/shutdown sequences. |

I²C addresses used by the sequences (**[reference]**): `0x66` (H.264 encoder),
`0x9c` (HDMI receiver; values are XOR `0xcc`), plus `0x98`, `0x64` and `0x02`.
`hd60-linux` identifies `0x64` as likely the scaler (**[guessed]** role; address is
**[reference]**). The first three match `elgato-gchd`'s mail ports and payloads.

### Boot and firmware upload

- The bridge firmware lives in RAM only and must be uploaded after every power-on
  (**[reference]**). A USB reset does not clear it; a full power cycle does
  (**[reference]**; also **[reference]** hardware note that disabling a sysfs USB
  port does not cut power).
- Upload uses bulk EP `0x01`, one Intel-HEX-like record per bulk write. Wire format:
  `len, addr_hi, addr_lo, type, data[len], checksum` **[reference]**.
  - `len <= 16`; all bytes in the record sum to `0 mod 256` **[reference]**.
  - Records start with an extended-linear-address record for `0x7000`; the final
    record has `type = 0x01` (EOF) **[reference]**.
  - The tested image is 1477 records, 30975 bytes negotiated wire format, SHA-256
    `285bae6c7313fe12be513ca6c7a1c6790eb0ff8071a8e306170987004d941ebb`
    **[reference]**.
- After the records, send the 8-byte command
  `08 00 00 00 70 00 00 00`, which starts execution at `0x70000000`
  **[reference]**.
- Then poll `0x02` (`wValue=0x01a1`) for up to about 1 s until it returns 4 bytes
  instead of stalling **[reference]**. `hd60-linux` treats USB errors during this
  brief restart window as "not up yet".
- **Never write to the device's flash.** The only firmware-like operation planned is
  this documented RAM upload plus start command. All other setup is replaying the
  recorded init sequences; no flash-write sequence is used.

### Init sequence and status polling

- A startup sequence is about 2,292 recorded operations for 1080p60 **[reference]**
  (`hd60-macos/src/init_seq.h`, 2,292 steps) plus a 333-step stop sequence
  **[reference]**.
- Operations are I²C writes, I²C reads, register poll loops (`write`, `read`, test
  `(value & mask) == expect`), and control IN/OUT requests **[reference]**. Status
  polls were folded into ready-waits and register polls into mask/expect loops
  **[reference]**.
- Before every I²C operation the host polls `0x06` for ready. Like Elgato's app, the
  references stop waiting after a bounded time and proceed anyway; only many
  consecutive timeouts in a row mean the I²C engine is wedged **[reference]**
  (`hd60-macos` uses up to 2,500 status polls per wait, proceeds, and errors after
  20 consecutive failed waits **[reference]**).
- Register poll loops are bounded (5,000 tries in both references) **[reference]**.
- The traced 720p60 and 1080p30 sequences contain an HDMI-receiver re-init whose
  lock poll never completes on replay **[reference]**. `hd60-linux` therefore derives
  them from 1080p60 by replacing only same-position changed ops; those derived
  sequences are **[reference]** and untested by us. Milestone 1 uses 1080p60 only.

### Encoder parameters (I²C `0x66`)

- Parameter writes are 8-byte I²C payloads `a9 83 <reg16> <value32>` **[reference]**.
- Value scrambling: bytes 4–5 = high 16 bits little-endian XOR `e1 fe`; bytes 6–7 =
  low 16 bits little-endian XOR `c7 3a` **[reference]**.
- Address scrambling (documented by `hd60-linux`): register bytes `r0 r1` map to
  encoder address `((r1 ^ 0x6e) << 8) | (r0 ^ 0xd7)` **[reference]**.
- Rate control registers, derived from average bitrate `A` kbit/s (max allowed
  40,000) **[reference]**:
  - `fd7a` max = `min(2A, 40000)`
  - `f37a` average = `A`
  - `db7a` min = `0.7A`
  - `d97a` secondary max = `min(1.8A, 40000)`
  - `fd7e` peak = `min(2.2A, 43501)`
- Other known registers include `d77a` GOP length (12 at 1080p60; 24 works),
  `597b`/`5f7b` output size in macroblocks, timing registers, and input/output size
  registers; see `hd60-linux/docs/protocol.md` **[reference]**.
- Some bad values stop the encoder until the card is power-cycled (unplugged); a USB
  reset is not enough **[reference]**. Milestone 1 only uses Elgato's recorded values
  (with optional documented bitrate derivation); no experimental register writes.

### Stream (EP `0x82`)

- MPEG-TS: H.264 High@4.0, 1920×1080 at 59.94 fps (60000/1001), IBBP GOP 12, up to
  about 40 Mbit/s; MPEG-1 Layer II audio, 48 kHz stereo, attenuated about 21 dB by
  the card **[reference]**.
- Video PES packets have no declared length; the last TS packet of a frame is padded
  with adaptation-field stuffing, which marks frame end **[reference]**.
- The encoder always runs at 59.94 fps in hardware; timing registers change only what
  the stream claims **[reference]**.
- Bulk IN transfers should be multiples of 188 bytes. `hd60-macos` uses eight async
  188 KB transfers; `hd60-linux` measured lower latency with 16 KB transfers
  **[reference]**.
- Picture states reported by `hd60-linux` **[reference]**: blank/HDCP = luma 0,
  card no-signal screen = luma 29, real black = luma 16. This project will not
  bypass HDCP.

### Clean shutdown

- Replay the 333-step stop sequence (stops the encoder and powers down the HDMI
  receiver) **[reference]**.
- Then repeat, up to 50 times at 100 ms intervals: I²C write `ab a9 0f a4 55` to
  `0x66`, read 3 bytes back, send control OUT `0x0c` with payload `0c 0b 80`, until
  the read-back is `33 44 55` **[reference]** (handshake originally from
  `elgato-gchd`). Skipping shutdown can leave the card needing a replug
  **[reference]**.

### HDMI input measurement and timing (later milestone)

- The HDMI receiver is at I²C `0x9c`. Select bank 0 with `00 cc`, then read receiver
  registers through the encoder bridge (`9d cd <reg>` to `0x66`, read 1 byte)
  **[reference]**.
- `64:63` / `66:65` values identify 1080p, 720p60, 720p50, 576p50 and no-signal
  **[reference]**; constants match `elgato-gchd`.
- `hd60-linux` rewrites input timing registers for 720p/576p inputs and uses the
  720p output setup **[reference]**. Not needed for milestone 1 (1080p input with
  Elgato's 1080p60 setup). Elgato's sequences only set the encoder for 1080p input;
  other inputs are black or cropped without this logic **[reference]**.

## Firmware acquisition and validation

Firmware is Elgato's and is **never committed to this repository**; it is fetched or
extracted on the user's machine.

- The tested source is Elgato's **Game Capture HD 2.11.14 (macOS)** package:
  `https://edge.elgato.com/egc/macos/egcm/2.11.14/final/Game_Capture_HD_2.11.14.zip`
  (about 85 MB, SHA-256
  `e00efce3433cad902400c610f4816fbecce414868a53aec70ef2d8ded9c1ba74`)
  **[reference]**.
- Inside it, `Game Capture HD.app/Contents/Frameworks/BeddoLibrary.dylib` contains
  the firmware records in a 22-byte stored layout:
  `len, pad, addr (u16 LE), type, data[16], checksum`; the extractor converts them
  to the wire layout the card expects and stops at the EOF record **[reference]**.
- The extracted image is 30,975 bytes with SHA-256
  `285bae6c7313fe12be513ca6c7a1c6790eb0ff8071a8e306170987004d941ebb`
  **[reference]**. Our implementation should validate record lengths, checksums and
  EOF, and report whether the image matches this tested hash.
- The same macOS zip can be downloaded and unzipped on Linux, macOS and Windows, so
  a single extraction path works for all three platforms; no Mac or Elgato install is
  needed **[reference]** (the `hd60-linux` fetch script does exactly this on Linux).
- Whether the Windows Elgato installer embeds the same library is **[guessed]** and
  not needed if the macOS zip path works.
- Repository tools may include an extractor and the public URL/hash, but must never
  include the downloaded archive, `BeddoLibrary.dylib`, or the extracted `.bin`.
- On an unknown hash, the default should be to warn/refuse unless the user
  explicitly overrides (design choice; the references warn and proceed).

## What is OS-specific vs portable

Portable core (same C source on all platforms):
- USB protocol constants, vendor request framing, I²C payload framing, status/poll
  helpers, encoder parameter scrambling/bitrate rewrite.
- Firmware record parsing/validation, dylib extraction, hash check, upload/start.
- Init/stop sequence data and replay engine.
- Stream reader (async bulk IN on `0x82`) and MPEG-TS byte output to a callback.
- Session/error state machine, diagnostics (libusb error names, init step index).
- CLI option parsing, firmware path lookup, recording to a file, optional UDP output.

OS-specific layers:

| Concern | Linux | macOS | Windows |
|---|---|---|---|
| USB access | libusb via usbfs; needs a udev rule (or root) for non-root access | libusb via IOKit; no kext/driver install; Homebrew `libusb` | libusb **WinUSB backend**; the device must be bound to WinUSB first (e.g. Zadig). Not usable with no driver bound. |
| Permissions/install | user installs udev rule `70-elgato-hd60.rules` (we give the command, never run sudo) | user installs `libusb`; app bundle needs sandbox entitlements if sandboxed | user binds WinUSB once (admin action in Zadig); our app needs no installer and no kernel driver |
| Console/process | POSIX signals (`SIGINT`/`SIGTERM`), `isatty`, binary stdout is default | same POSIX model | `SetConsoleCtrlHandler` for Ctrl+C; `_setmode(_O_BINARY)` for piped stdout; `wmain`/wide paths for Unicode; own argument parser |
| Paths | `~/.local/share/hd60/` or repo `firmware/` | same / app support dir | `%LOCALAPPDATA%\hd60\` or next to `hd60.exe`; also `--firmware PATH` |
| Event loop | libusb `handle_events` | same | same libusb API; poll for replug rather than relying on platform hotplug behavior (design choice) |
| Publishing capture | `hd60-linux` uses v4l2loopback + PipeWire; optional later | OBS plug-in / CoreMediaIO extension (needs paid signing for system extension) | no portable userspace virtual camera; use file/UDP to OBS Media Source or VLC; preview later via Media Foundation or FFmpeg |
| Decode/preview | `hd60-linux` uses FFmpeg + PipeWire | OBS plugin uses OBS's FFmpeg | portable app can start without decode (record/UDP); native preview via Windows Media Foundation H.264 decoder is **[guessed]** for MP2 audio (may need FFmpeg for audio) |
| Build | gcc/clang + libusb-1.0 dev | clang + Homebrew libusb | x86_64-w64-mingw32-gcc + static libusb built for mingw-w64 |

Design consequences:
- Use C11 + libusb-1.0 for the portable core (matches `hd60-macos`, avoids Rust +
  PipeWire/FFmpeg dependencies in the core, easiest mingw-w64 cross-compile).
- Replace `hd60-macos`'s `setjmp`/`longjmp` global error path and POSIX calls with
  explicit error returns and a small platform abstraction layer.
- Keep the iOS-like "one device per process" limitation for M1; it matches both
  references and keeps USB ownership simple.

## What can be reused

| From | Item | License | Reuse plan |
|---|---|---|---|
| `hd60-macos` | `src/device.c`, `src/device.h`, `src/hd60.c`, `src/hd60.h` | MIT (Filipe Brito Ferreira) | Port boot, replay, stream, bitrate rewrite, shutdown and CLI behavior to portable C core; keep copyright/attribution. |
| `hd60-macos` | `src/init_seq.h` (stop + 1080p60/720p60/1080p30) | MIT (Filipe Brito Ferreira) | Reuse 1080p60 + stop data in M1 with license notice; derived modes later from `hd60-linux`'s generator, not the failing traced 720p/1080p30 arrays. |
| `hd60-macos` | `tools/extract-firmware.py`, `tools/decode-params.py`, `tools/gen-replay.py` | MIT | Reimplement extraction/validation in the portable app; use decoding/trace notes for docs and tests. |
| `hd60-linux` | `src/firmware.rs`, `src/protocol.rs` | MIT (adorabledev) | Port constants, record parser, dylib extractor, scrambling and bitrate formulas to C; keep notice. |
| `hd60-linux` | `src/input.rs`, `tools/gen_init_seq.py` | MIT (adorabledev) | Later milestone: input format detection/timing overrides and derived mode generation. |
| `hd60-linux` | `src/fake.rs`, `tests/` | MIT (adorabledev) | Adopt the "fake card behind a transport interface" test pattern for host-only unit tests. |
| `hd60-linux` | `udev/70-elgato-hd60.rules`, `scripts/fetch-firmware.sh` | MIT | Copy rule; reuse URL/zip hash and extraction flow (documented commands, no auto-install). |
| `hd60-linux` | `docs/protocol.md`, `docs/hardware-notes.md` | MIT | Source of protocol/hardware facts marked **[reference]**; re-verify on our own hardware before marking **[verified]**. |
| Both (`elgato-gchd` credit) | shutdown handshake, receiver registers | MIT (via references) | Keep credits in docs/THIRD_PARTY. |

Not reused:
- `hd60-linux`'s Rust v4l2loopback/PipeWire daemon stack and FFmpeg decode pipeline
  (Linux-only; optional later).
- `hd60-macos`'s OBS plugin and CoreMediaIO camera extension (macOS-specific; later).
- Any Elgato firmware, Elgato installer, decompiled code, or captured USB traces
  (never committed). Reference tooling may describe how to capture local traces, but
  traces stay untracked.

## Windows port plan

Goal: a portable `hd60.exe` (x86_64) using libusb + WinUSB, no installer, with
user-supplied firmware. Start as a CLI; add a small portable Win32 GUI only after
the CLI works.

1. **Core extraction and cleanup**
   - Create a portable C core with the protocol/init/firmware/stream logic.
   - Build with normal POSIX toolchain on Linux first; verify init replay against a
     fake transport and firmware parser on synthetic records.
2. **Cross-compile setup (commands for the user, not run by the agent)**
   - On this Debian host, `gcc-mingw-w64-x86-64` is available in apt but not
     installed; `pkg-config` and Rust are also absent. Suggested user commands:
     ```sh
     sudo apt-get update
     sudo apt-get install gcc-mingw-w64-x86-64 binutils-mingw-w64-x86-64 \
       make autoconf automake libtool pkg-config cmake
     ```
   - Build a pinned libusb release for the mingw target as a static library
     (`--host=x86_64-w64-mingw32 --enable-static --disable-shared`, or CMake
     toolchain), install into an untracked sysroot.
   - Add Makefile targets: native host build and `windows` cross-build. Link libusb
     statically plus the libs its `.pc`/CMake package lists (likely `setupapi` and
     standard Windows import libs); use `-static` for libgcc/winpthread if needed so
     the result is a standalone `.exe`. Verify with `file` (PE32+). Note: whether
     any extra DLL/runtime is pulled in is **[guessed]** until the first build.
3. **Windows runtime prerequisites (user does these on Windows)**
   - Plug in the card. That the card is non-UVC and needs WinUSB is
     **[reference]**; the exact default Windows driver/device-manager behavior
     before WinUSB is bound is **[guessed]**.
   - Bind WinUSB to `0fd9:005c` using Zadig (select the HD60, choose WinUSB,
     install). This is a one-time admin action on the user's machine. Close Elgato's
     Game Capture HD software first; only one program can claim the interface.
     Document how to revert (uninstall/replace driver via Device Manager/Zadig).
   - Quit any Elgato software; do not run it alongside this app.
4. **App behavior**
   - Planned M1 CLI:
     ```text
     hd60.exe detect
     hd60.exe firmware extract BeddoLibrary.dylib -o hd60-bridge.bin
     hd60.exe capture --firmware hd60-bridge.bin -o capture.ts
     ```
     Final option names will be settled in M1; defaults: firmware next to the exe
     or `%LOCALAPPDATA%\hd60\hd60-bridge.bin`, 1080p60, Elgato's ~40 Mbit/s bitrate.
   - `detect` is read-only (no firmware upload); `capture` boots if needed, replays
     1080p60, records the raw MPEG-TS stream, and on Ctrl+C runs the clean shutdown.
   - Later Windows additions: UDP stream to OBS/VLC, optional preview window (Media
     Foundation H.264 or optional FFmpeg), bitrate/mode options, input detection.
   - No kernel-mode virtual camera in the portable app (requires signing); OBS/VLC
     can consume the `.ts` file or UDP stream instead.
5. **Testing**
   - The agent cannot run Windows or see video. Provide exact `.exe` test commands
     and wait for the user's result. Host-only unit tests cover parsing, scrambler,
     init replay with fake transport and CLI argument logic.

## First milestone (M1)

**Goal:** detect the card, upload firmware, and dump the H.264 (MPEG-TS) stream to a
file on Linux, macOS and Windows (cross-compiled).

In scope:
1. Repo build skeleton and portable core in C11 + libusb, platform layer for
   POSIX and Win32 minimal APIs.
2. Firmware extraction/validation tool (from `BeddoLibrary.dylib`, local-file only,
   no download in app), with SHA-256 check against the tested image and no firmware
   committed. Tests use synthetic records only.
3. Device detection: enumerate `0fd9:005c`, check USB speed, print interface 0 and
   endpoints (`0x01`, `0x82`, `0x81`, `0x83`), and report whether bridge firmware is
   already responding to `0x02` (stall = not booted). Read-only.
4. Firmware upload if not booted: parse/validate records, bulk OUT on `0x01` one
   record per write, send `08 00 00 00 70 00 00 00`, poll `0x02` for up to ~1 s.
5. Replay the 1080p60 init sequence (stop sequence + clean shutdown handshake on
   Ctrl+C), with bounded ready/poll loops and init step number in errors.
6. Stream EP `0x82` via async bulk IN transfers (16 KB or 188 KB multiples, 8 in
   flight) to a user-chosen `.ts` file; flush safely; stop on Ctrl+C. Optional
   `--bitrate` using the documented rate-control rewrite is a small extra if time
   allows; default uses recorded values.
7. Host-only unit tests with a fake transport: firmware parser/extractor, I²C
   framing, parameter encode/decode, init replay loop behavior; no real hardware
   data in tests.

Deliverables:
- `hd60` Unix binary and `hd60.exe` Windows cross-compiled binary (build outputs
  untracked).
- `hd60 detect`, `hd60 firmware extract <dylib> [-o <bin>]`,
  `hd60 capture --firmware <bin> -o <out.ts>` (naming may be adjusted during M1).
- README/plan updated with build, driver-permission and test commands; credits and
  `THIRD_PARTY/` license texts when reference code/data is first copied.

Acceptance criteria (user-verified, since the agent has no card and cannot see
video):
- On Linux (after user installs libusb dev and the udev rule):
  - `./hd60 detect` finds `0fd9:005c` and reports endpoint/interface and boot state.
  - `./hd60 capture --firmware firmware/hd60-bridge.bin -o capture.ts` runs, Ctrl+C
    exits cleanly, and a second run works without replugging.
  - `ffprobe -v error -show_streams capture.ts` (or VLC/OBS) shows H.264 High,
    1920×1080 at 59.94 fps (plus MPEG-2 audio 48 kHz stereo), and the file grows at
    roughly 5 MB/s (about 270–300 MB/min at ~40 Mbit/s). HDCP-protected sources
    still produce a valid black stream; that is expected.
- On macOS (after user installs libusb/pkconfig via Homebrew): same commands work
  without a kext.
- On Windows (after user binds WinUSB with Zadig and reports results): `hd60.exe
  detect`, firmware extraction and `capture.ts` recording work; user confirms with
  `ffprobe`, VLC or OBS.
- No firmware, Elgato binaries/installers, decompiled code or traces in Git history.
- No flash-writing commands exist in the code; only reference-documented sequences
  are replayed.
- Failure messages include the libusb error name and init step index; firmware
  errors are distinguished from device errors.

Out of scope for M1:
- GUI/preview, virtual camera, OBS plug-in, macOS camera extension.
- Video/audio decoding, audio extraction, remuxing.
- Automatic HDMI input detection, 720p/576p timing support, 720p60/1080p30 modes.
- Reconnect/recovery loops after unplug (retry manually first; policy later).
- B-frame/GOP research, experimental register overrides, HDCP (never).

## Risks and open questions

- Cross-compilation tooling is absent on this machine; first Windows build needs
  the user to install mingw-w64 (commands above). No Wine/Windows environment here,
  so runtime verification is entirely by the user.
- WinUSB driver binding is a manual Windows prerequisite and can interfere with
  Elgato's software; document clearly and provide revert steps.
- Windows behavior of libusb (enumeration, hotplug, timing of async cancellation,
  console Ctrl+C cleanup) is **[guessed]** until tested on Windows.
- Firmware availability/hash: Elgato could change the 2.11.14 URL; we keep the
  hash and allow user-supplied extracted images. Never commit the package.
- Init sequence data is MIT-licensed in the references but originates from Elgato
  app traces; keep attribution notices and do not include raw traces.
- Hardware tests must be driven by the user; every protocol claim stays
  **[reference]** until we reproduce it.

## References

- `hd60-macos`: https://github.com/fbritoferreira/hd60-macos — commit
  `344b704f6075bdbd6bcc3445bfd7ba67bbbc29d4`, MIT.
- `hd60-linux`: https://github.com/adorabledev/hd60-linux — commit
  `967d9fa7381c83743c4d25924741292778f493900b24177f590cb159db531c8f`, MIT.
- `elgato-gchd`: https://github.com/tolga9009/elgato-gchd — MIT, credited by both
  references for register groundwork and the processor-off handshake.
- Local study clones (outside this repo):
  `/media/vin/AIO/Projects/hd60-refs/hd60-macos`,
  `/media/vin/AIO/Projects/hd60-refs/hd60-linux`.
