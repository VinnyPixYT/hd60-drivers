# HD60 driver plan

Status: Linux milestone 1 is implemented in C11 + libusb. Its core capture path
passed host-only fake-card tests and Linux hardware tests on 2027-01-01 with a
720p60 source. Only the behavior recorded under
[Milestone 1 Linux hardware validation](#milestone-1-linux-hardware-validation-2027-01-01)
and [Windows VM validation](#windows-vm-validation-2027-01-01) is **[verified]**;
all other paths remain unverified. Windows `hd60.exe` has been tested only in a
QEMU Windows VM, where control, upload and shutdown paths worked but captures
still show MPEG-TS packet loss (known issue). See
[Milestone 1 implementation status](#milestone-1-implementation-status-2027-01-01)
and [docs/WINDOWS.md](WINDOWS.md).

Target device: the **original Elgato Game Capture HD60**, USB `0fd9:005c`.
This is not the HD60 S, HD60 S+, HD60 X or HD60 Pro; those are different devices
(the S+/X are UVC and need no driver).

## Claim labels

Every protocol claim below is tagged with one of:

- **[verified]** — reproduced on hardware in this project's tests. The
  2027-01-01 baseline used the reference `hd60-linux` driver and the later
  2027-01-01 M1 test used our own Linux binary; only what those tests actually
  demonstrated is marked verified below.
- **[reference]** — taken from prior work (`hd60-macos` and/or `hd60-linux`). Both
  projects report hardware testing on the original HD60; the 2027-01-01 baseline
  reproduced part of that with `hd60-linux` and is marked **[verified]** below.
- **[guessed]** — not established by either reference; must be tested before relying
  on it.

The references also credit [elgato-gchd](https://github.com/tolga9009/elgato-gchd)
(MIT) for register-level groundwork and the shutdown handshake.

## Baseline hardware validation (2027-01-01)

Before writing our own driver, the reference `hd60-linux` (commit `967d9fa`) was
run on the original HD60 on Debian 13 (x86_64). This validates the reference
protocol path on our hardware; it does **not** validate our code.

Setup and results:

- The original HD60 enumerated as `0fd9:005c` on the test host **[verified]**.
- `scripts/smoke.sh 10`: **PASS**. Uploading the tested firmware image (1477
  records) succeeded and the card streamed **[verified, reference driver]**.
- The driver measured a 720p60 HDMI input and reconfigured the card from its
  initial 1080p setup to the 720p60 input/output setup **[verified, reference
  driver]**.
- The 10 s smoke capture was 12 MB: H.264 1280×720 at 60000/1001 fps, live
  picture (YAVG 146), audio present with mean volume -38.0 dB **[verified for
  that capture]**.
- A separate ~19 s capture played in `ffplay`: H.264 High profile, 720p at
  59.94 fps plus MPEG-1 Layer II audio at 48 kHz stereo; one H.264 decode error
  occurred and was concealed during playback **[verified for that capture]**.
- Passthrough monitor (HDMI OUT) showed no input for about half the recording,
  then flicker; the captured playback did not show this and replacing the HDMI
  OUT cable fixed the flicker **[observation; cable issue, not investigated
  further]**.

Not established by this baseline (still **[reference]** or **[guessed]**):

- Our own driver, the macOS path, and any Windows/WinUSB behavior (our own Linux
  driver was tested separately; see the next section).
- 1080p60/1080p30 output streaming, 1080p/720p50/576p50 inputs, HDCP and
  no-signal picture states, bitrate/parameter overrides, isolated
  receiver-register values, and the clean-shutdown handshake acknowledgement
  (smoke only proved the stop path exited 0 within the script timeout).
- The tested baseline source is 720p60, so milestone 1's 1080p60-only setup
  would need a 1080p source or the `hd60-linux` input-detection/720p60 port
  before reproducing this capture on that source.

## Milestone 1 Linux hardware validation (2027-01-01)

Our own Linux binary from commit `94b8d33` was tested on the same original HD60,
Debian 13 x86_64 host and 720p60 source. Verified results:

- Cold start: uploaded the tested firmware image (1477 records), detected the HDMI
  input as 720p60, reconfigured from the initial 1080p setup, streamed, and exited
  cleanly on Ctrl+C **[verified]**.
- Second run without replugging: saw the bridge firmware already running, skipped
  upload, streamed, and exited cleanly on Ctrl+C **[verified]**.
- The two captures (`ours.ts`, 95 MB, and `ours2.ts`, 26 MB) were H.264 High
  profile, 1280×720 at 59.94 fps plus MPEG-1 Layer II audio at 48 kHz stereo; the
  user confirmed good video and audio **[verified for those captures]**.
- Each capture showed one H.264 decode error in `ffplay`. `ffmpeg -v error -i`
  reports exactly one error in each file, matching the baseline reference-driver
  capture (`capture.ts`, also one error). After removing the last H.264 access unit
  from each raw extracted video stream, all three decode with zero errors. TS sync
  and continuity counters are intact after the initial non-TS bytes in our two
  captures. Likely cause: truncation of the final access unit when capture stops,
  not dropped USB data mid-stream. No fix is applied yet **[observed; root cause
  not proven]**.

Not verified by this test (labels stay as documented above): `detect`, explicit
`--input` overrides, `--bitrate`, `--param`, 1080p streaming, 720p50/576p50/1080i/
480p inputs, HDCP/no-signal behavior, the shutdown `33 44 55` acknowledgement,
periodic 2 s input rechecks while streaming, macOS, and Windows/WinUSB.

## Windows VM validation (2027-01-01)

`hd60.exe` was run only in a QEMU Windows VM (Windows `10.0.26300.7674`) with the
HD60 passed through by QEMU `usb-host` and bound to WinUSB with Zadig. Physical
Windows hardware was not tested.

Verified in that VM:

- WinUSB enumeration and read-only `hd60.exe detect` found `0fd9:005c` at high
  speed with interface 0 and endpoints `0x01`, `0x81`, `0x82`, `0x83`
  **[verified in QEMU Windows VM]**.
- Cold firmware upload reported `bridge firmware: not running (request 0x02
  stalled)` before upload, uploaded all 1477 records of the tested firmware,
  auto-detected 720p60 from the initial 1080p setup, reconfigured, streamed, and
  shut down with `card shut down` and exit code 0
  **[verified in QEMU Windows VM]**.
- A second run without replugging skipped firmware upload and streamed
  **[verified in QEMU Windows VM]** (one earlier warm run logged
  `shutdown handshake did not complete`).
- Binary firmware extraction to a file, `-o -` stdout redirection and stdin
  `-` input all produced the tested firmware SHA-256
  **[verified in QEMU Windows VM]**.

Known issue in the QEMU Windows VM captures:

- Raw `.ts` files captured in the VM have MPEG-TS continuity-counter
  discontinuities (lost packets) and FFmpeg decode errors. Direct Linux captures
  on the same card/source have 0 continuity errors.
- With 64x16 KiB in-flight transfers and a 16 MiB writer-thread ring buffer,
  two 60 s auto-input xHCI captures had 122 and 59 continuity errors
  (613 and 286 minimum missing packets); a 60 s `--input 720p60` capture had 31
  continuity errors. Both xHCI and EHCI passthrough showed loss, EHCI worse.
- The writer thread reduced loss substantially but did not eliminate it; root
  cause remains unproven (QEMU/USB passthrough or guest USB stack is suspected).
  Playback inside Windows was not observed. The writer-thread changes and
  64x16 KiB transfers are not a complete fix.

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

The 2027-01-01 baseline uploaded firmware on EP `0x01` and streamed MPEG-TS from
EP `0x82` successfully **[verified]**; the remaining endpoint details and unused
`0x81`/`0x83` stay **[reference]**.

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
    **[reference]**. Baseline uploading this 1477-record tested image succeeded
    and the bridge started on our card **[verified]**; our Linux M1 driver repeated
    the cold upload of this image and the bridge started on 2027-01-01 **[verified]**.
    The byte-level record layout was not independently inspected here and stays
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
- The baseline reference run drove the recorded init/poll machinery from cold
  boot through stream start **[verified, reference driver]**; the timeout values
  above stay **[reference]**.
- Our Linux M1 driver replayed the recorded 1080p60 setup and the derived 720p60
  setup during auto input reconfiguration and produced a valid 720p60 stream on
  2027-01-01 **[verified]**; 1080p60 stream output and the other modes remain
  unverified.
- The traced 720p60 and 1080p30 sequences contain an HDMI-receiver re-init whose
  lock poll never completes on replay **[reference]**. `hd60-linux` therefore derives
  them from 1080p60 by replacing only same-position changed ops **[reference]**.
  In the 2027-01-01 baseline, the derived 720p60 setup worked when the card was
  reconfigured from the initial 1080p setup to a 720p60 input **[verified]**.
  The derived 1080p30 setup and 1080p60 stream output were not validated;
  milestone 1 starts with the 1080p60 path.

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
  The baseline did not exercise bitrate overrides or raw parameter writes; all
  encoder-parameter derivations and warnings remain **[reference]**.

### Stream (EP `0x82`)

- MPEG-TS: H.264 (reference reports High@4.0, 1920×1080 at 59.94 fps
  (60000/1001), IBBP GOP 12, up to about 40 Mbit/s) plus MPEG-1 Layer II audio,
  48 kHz stereo, attenuated about 21 dB by the card **[reference]**. Baseline
  verified a captured stream with H.264 High profile, 1280×720 at 59.94 fps and
  MPEG-1 Layer II audio at 48 kHz stereo **[verified]**; the ~21 dB attenuation
  figure was not measured against a known input level.
- Video PES packets have no declared length; the last TS packet of a frame is padded
  with adaptation-field stuffing, which marks frame end **[reference]**.
- The encoder always runs at 59.94 fps in hardware; timing registers change only what
  the stream claims **[reference]**.
- Bulk IN transfers should be multiples of 188 bytes. `hd60-macos` uses eight async
  188 KB transfers; `hd60-linux` measured lower latency with 16 KB transfers
  **[reference]**.
- Our Linux M1 captures on 2027-01-01 confirmed H.264 High profile, 1280×720 at
  59.94 fps and MPEG-1 Layer II audio at 48 kHz stereo, with good video/audio
  confirmed by the user **[verified for those captures]**. Baseline capture showed
  a live picture (YAVG 146) **[verified for that capture]**. The classification
  constants were not exercised (no HDCP/no-signal
  test) and remain **[reference]**: blank/HDCP = luma 0, card no-signal screen =
  luma 29, real black = luma 16. This project will not bypass HDCP.

### Clean shutdown

- Replay the 333-step stop sequence (stops the encoder and powers down the HDMI
  receiver) **[reference]**.
- Then repeat, up to 50 times at 100 ms intervals: I²C write `ab a9 0f a4 55` to
  `0x66`, read 3 bytes back, send control OUT `0x0c` with payload `0c 0b 80`, until
  the read-back is `33 44 55` **[reference]** (handshake originally from
  `elgato-gchd`). Skipping shutdown can leave the card needing a replug
  **[reference]**. Baseline: `smoke.sh` sent SIGINT and the recorder stopped
  within the script's 10 s window with exit code 0 **[verified]**. Our Linux M1
  driver exited cleanly on Ctrl+C in two runs, and a second run without replugging
  worked **[verified for the stop/rerun path]**; whether the `33 44 55`
  acknowledgement was reached was not separately recorded, so the stop-sequence
  details stay **[reference]**.

### HDMI input measurement and timing (later milestone)

- The HDMI receiver is at I²C `0x9c`. Select bank 0 with `00 cc`, then read receiver
  registers through the encoder bridge (`9d cd <reg>` to `0x66`, read 1 byte)
  **[reference]**.
- `64:63` / `66:65` values identify 1080p, 720p60, 720p50, 576p50 and no-signal
  **[reference]**; constants match `elgato-gchd`.
- `hd60-linux` rewrites input timing registers for 720p/576p inputs and uses the
  720p output setup **[reference]**. Baseline verified receiver measurement and
  reconfiguration from the initial 1080p setup to a 720p60 input worked on our
  source **[verified for the reference driver]**. Our Linux M1 driver also
  measured the 720p60 input and reconfigured from the initial 1080p setup to a
  valid 720p60 stream on 2027-01-01 **[verified]**; the 2 s periodic recheck while
  streaming was not separately observed and remains **[reference]**. Elgato's
  sequences only set the encoder for 1080p input; other inputs are black or
  cropped without this logic **[reference]**.
- Note: `hd60-linux/src/input.rs` has `0xb0c1` in `detect()`, while its protocol
  docs and tests expect `0xb0c3` for 576p50 **[reference]**. Our port uses
  `0xb0c3` and has a host unit test for it; 576p50 on hardware is unverified.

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
  **[reference]**. Baseline installed and uploaded this 1477-record tested image
  and the card accepted it and streamed **[verified]**; the URL/zip layout and
  hashes above remain **[reference]** as implemented by the references. Our
  implementation should validate record lengths, checksums and EOF, and report
  whether the image matches this tested hash.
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
| Console/process | POSIX signals (`SIGINT`/`SIGTERM`), `isatty`, binary stdout is default | same POSIX model | `SetConsoleCtrlHandler` for Ctrl+C; `_setmode(_O_BINARY)` for piped stdin/stdout; ANSI paths/args for now (wide/Unicode paths later) |
| Paths | `~/.local/share/hd60/` or repo `firmware/` | same / app support dir | `%LOCALAPPDATA%\hd60\`; also `--firmware PATH` and `-o PATH` |
| Event loop | libusb `handle_events` | same | same libusb API; poll for replug rather than relying on platform hotplug behavior (design choice) |
| Publishing capture | `hd60-linux` uses v4l2loopback + PipeWire; optional later | OBS plug-in / CoreMediaIO extension (needs paid signing for system extension) | no portable userspace virtual camera; use file/UDP to OBS Media Source or VLC; preview later via Media Foundation or FFmpeg |
| Decode/preview | `hd60-linux` uses FFmpeg + PipeWire | OBS plugin uses OBS's FFmpeg | portable app can start without decode (record/UDP); native preview via Windows Media Foundation H.264 decoder is **[guessed]** for MP2 audio (may need FFmpeg for audio) |
| Build | gcc/clang + libusb-1.0 dev | clang + Homebrew libusb | x86_64-w64-mingw32-gcc + official static libusb 1.0.30 (WinUSB) |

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
| `hd60-linux` | `src/input.rs`, `tools/gen_init_seq.py` | MIT (adorabledev) | Reused in M1 to reproduce the 720p60 baseline: input format detection/timing overrides, derived 720p60 sequence generation and periodic input rechecks. |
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
2. **Cross-compile setup (implemented 2027-01-01)**
   - mingw-w64 is installed (`x86_64-w64-mingw32-gcc` 14-win32, binutils 2.44).
   - Official libusb 1.0.30 Windows binaries were downloaded outside the repo to
     `/media/vin/AIO/Projects/hd60-refs/libusb-1.0.30` (archive SHA-256
     `7fb1dfec805b97983763d7d0ae244320da12add1003d4249c96cc4d586398c79`), using
     `include/libusb.h` and `MinGW64/static/libusb-1.0.a`.
   - `make windows` cross-builds `hd60.exe` with `-static`; `WIN_LIBUSB_DIR` can
     point to another extracted official libusb archive. `file` reports PE32+
     x86-64 console; `objdump -p` imports only `KERNEL32.dll` and `msvcrt.dll`
     (libusb is embedded statically). No `.exe`/library is committed.
3. **Windows runtime prerequisites (user does these on Windows)**
   - Plug in the card. That the card is non-UVC and needs WinUSB is
     **[reference]**; the exact default Windows driver/device-manager behavior
     before WinUSB is bound is **[guessed]**.
   - Bind WinUSB to `0fd9:005c` using Zadig (select only that USB ID, choose
     WinUSB, install), and revert it via Device Manager; full steps and warnings are
     in [docs/WINDOWS.md](WINDOWS.md). This is a one-time admin action on the
     user's machine. Close Elgato's Game Capture HD software first; only one program
     can claim the interface.
   - Quit any Elgato software; do not run it alongside this app.
4. **App behavior**
   - M1 CLI implemented with the same commands/options as Linux:
     ```text
     hd60.exe detect
     hd60.exe firmware extract BeddoLibrary.dylib [-o hd60-bridge.bin]
     hd60.exe capture [--firmware hd60-bridge.bin] -o capture.ts
     ```
     Default firmware path: `%LOCALAPPDATA%\hd60\hd60-bridge.bin`; default input
     is `auto` (initial 1080p setup, HDMI measurement, derived 720p60 setup,
     periodic rechecks), matching the Linux binary.
   - Win32 platform code (`src/platform_win32.c`) installs a
     `SetConsoleCtrlHandler` Ctrl+C/Break/Close handler, uses `Sleep` and
     `GetTickCount64`, puts stdin/stdout in binary mode for pipe output/input, and
     creates parent directories for the default firmware path.
   - `detect` is read-only (no firmware upload); `capture` boots if needed, sets up,
     records the raw MPEG-TS stream, and on Ctrl+C runs the clean shutdown.
   - Later Windows additions: UDP stream to OBS/VLC, optional preview window (Media
     Foundation H.264 or optional FFmpeg), wide/Unicode paths.
   - No kernel-mode virtual camera in the portable app (requires signing); OBS/VLC
     can consume the `.ts` file or UDP stream instead.
5. **Testing**
   - The agent cannot run Windows hardware tests or see video;
     [docs/WINDOWS.md](WINDOWS.md) gives Zadig, firmware-copy and `.exe` test
     commands. `hd60.exe` has since been tested in a QEMU Windows VM: control,
     upload and shutdown paths passed; VM captures still show TS packet loss
     (known issue, see [Windows VM validation](#windows-vm-validation-2027-01-01)).

## Porting milestone 1 to Windows: Rust vs C

Milestone 1 on Windows only needs to detect `0fd9:005c`, upload firmware on EP
`0x01`, replay setup (in practice also the `hd60-linux` input detection and derived
720p60 setup, because the baseline source is 720p60), and dump EP `0x82` MPEG-TS to
a file.

| Aspect | Reuse `hd60-linux` (Rust) | Reuse `hd60-macos` (C) |
|---|---|---|
| Core logic | `protocol.rs`, `firmware.rs`, `device.rs`, `input.rs`, fake-card tests | `device.c`, `hd60.c`, `init_seq.h` data (~2,300-op sequences) |
| USB stack | Crate uses **nusb**, not libusb; would need a libusb transport (e.g. `rusb`/`libusb1-sys`) or accept nusb instead of the libusb+WinUSB requirement | Already libusb-1.0; links static libusb for WinUSB directly |
| Linux-only baggage | PipeWire, v4l2loopback, systemd, FFmpeg decode and daemon code must be feature-gated or split into a portable crate before a Windows target builds | None; no FFmpeg/PipeWire dependency for raw dump |
| Existing behaviour | Most complete: input detection, derived 720p60, firmware validation/extraction, recovery, host tests | Simple 1080p60 path; upstream raw 720p60/1080p30 traces fail replay; no input detection or extractor |
| Cross-compile from Debian | `rustup target add x86_64-pc-windows-gnu` + mingw linker; still needs libusb or nusb Windows backend | `gcc-mingw-w64-x86-64` + static libusb build; one C codebase |
| License | MIT (keep notice) | MIT (keep notice) |

WinUSB setup (user, on Windows): bind `0fd9:005c` to WinUSB once with Zadig
(admin, select device, choose WinUSB, install) while Elgato software is closed;
only one program can hold interface 0. No custom kernel driver or installer from
us; document how to revert the driver. This was exercised in the QEMU Windows VM.

Actual cross-build (2027-01-01; no sudo/install needed on the current host):
```sh
cd /media/vin/AIO/Projects/hd60-refs
curl -fLO https://github.com/libusb/libusb/releases/download/v1.0.30/libusb-1.0.30.7z
sha256sum libusb-1.0.30.7z  # 7fb1dfec805b97983763d7d0ae244320da12add1003d4249c96cc4d586398c79
mkdir -p libusb-1.0.30
7z x -y -olibusb-1.0.30 libusb-1.0.30.7z include MinGW64/static
cd ../hd60-drivers
make windows
```
(The historical alternative in Rust was not taken.)

**Recommendation:** write the Windows M1 app in **C11 + libusb-1.0**. Start from
`hd60-macos`'s small `device.c`/`hd60.c`/`init_seq.h` and port the needed pieces
from `hd60-linux` (`protocol.rs`, `firmware.rs`, and minimal `input.rs`/derived
720p60 setup). This directly satisfies libusb+WinUSB, keeps the executable small
with no FFmpeg/PipeWire dependencies, and cross-compiles cleanly with mingw-w64.
The Rust path is viable if we later want one language everywhere, but it means
carving out a portable crate and swapping the USB layer anyway; it is more work
for M1.

## First milestone (M1)

**Goal:** detect the card, upload firmware, and dump the H.264 (MPEG-TS) stream to a
file on Linux, macOS and Windows (cross-compiled).

### Milestone 1 implementation status (2027-01-01)

Implemented in this repository and covered by host tests with synthetic
records/fake transport. Linux hardware tests on 2027-01-01 verified only the
subset listed under [Milestone 1 Linux hardware validation](#milestone-1-linux-hardware-validation-2027-01-01);
all other behavior is still unverified.

- `src/cli.c` + `src/usb_libusb.c`: `hd60 detect`, `hd60 firmware extract`,
  `hd60 capture` with default firmware path, file output, `--input`,
  `--bitrate`, advanced `--param` and `-v`.
- Portable core (`src/protocol.c`, `src/firmware.c`, `src/device.c`,
  `src/input.c`, `src/session.c`, `src/init_seq.c`, `src/sha256.c`,
  `src/transport.c`, `src/file_writer.c`, `src/platform_posix.c`):
  firmware validation/extraction and tested-SHA check; boot upload and start;
  1080p60/derived 720p60 init replay; bitrate/parameter rewrites; HDMI input
  timing and detection (initial and every 2 s during streaming); 64 in-flight
  16 KiB async bulk-IN transfers; 16 MiB capture writer thread with bounded ring
  buffer (drain/flush on stop, explicit overflow abort) and exit stats;
  Ctrl+C/SIGTERM stop; stop sequence and processor-off handshake; errors report
  libusb name and init step.
- `Makefile` builds `./hd60` natively on Linux, runs `make test`, and cross-builds
  `hd60.exe` with `make windows`; `tools/ts_check.py` checks MPEG-TS continuity;
  `udev/` contains the reference udev rule; `THIRD_PARTY/` contains both MIT
  notices; `docs/WINDOWS.md` covers WinUSB setup/revert, firmware copy and
  Windows test commands.
- `tests/` cover firmware parsing/extraction/hash, I²C framing, encoder
  scrambling/bitrate, init table shape and replay, boot/poll/shutdown fakes,
  input detection/overrides, session stop/sink-close/source-error paths,
  initial/periodic auto input reconfiguration, and writer-thread drain/wrap/
  overflow/write-error behavior.

Status of verification and remaining work:

- Linux hardware verification on 2027-01-01 passed for cold firmware upload, auto
  720p60 detection/reconfiguration from 1080p, streaming, clean Ctrl+C shutdown,
  and a second run without replugging. Other Linux paths were not exercised and
  stay unverified.
- Windows cross-compilation is implemented: `make windows` builds `hd60.exe`
  statically with libusb 1.0.30 (Win32 platform layer: Ctrl+C via
  `SetConsoleCtrlHandler`, binary stdin/stdout mode, `%LOCALAPPDATA%` firmware path,
  Win32 writer thread primitives). The PE32+ binary imports only `KERNEL32.dll` and
  `msvcrt.dll`. It has been tested only in a QEMU Windows VM; control, upload,
  shutdown and binary firmware checks passed, but VM capture files have known TS
  packet loss (see [Windows VM validation](#windows-vm-validation-2027-01-01)).
  Physical Windows hardware and Windows playback remain untested.
- macOS build/hardware test is still not done.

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
8. Pulled in during M1 to match the baseline 720p60 source: HDMI input detection
   and timing overrides, derived 720p60 setup, and periodic input rechecks while
   streaming (from `hd60-linux`); advanced `--param`/`--bitrate` encoder rewrites.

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
  - `./hd60 capture --firmware ~/.local/share/hd60/hd60-bridge.bin -o capture.ts`
    runs with the 720p60 source (the baseline source), Ctrl+C exits cleanly, and a
    second run works without replugging.
  - `ffprobe -v error -show_streams capture.ts` (or VLC/OBS) shows H.264 High,
    1280×720 at 59.94 fps plus MPEG-1 Layer II audio 48 kHz stereo for that 720p60
    source (a 1080p source should show 1920×1080 at 59.94 fps), and the file grows
    at roughly the reference rate (~12 MB per 10 s in the baseline). HDCP-protected
    sources still produce a valid black stream; that is expected.
- On macOS (after user installs libusb/pkconfig via Homebrew): same commands work
  without a kext (not built/tested yet).
- On Windows (after user binds WinUSB with Zadig and reports results per
  `docs/WINDOWS.md`): `hd60.exe detect`, firmware extraction (including binary
  stdout mode), clean Ctrl+C capture, and a second run without replugging work;
  user confirms picture/sound with `ffprobe`, VLC or OBS. Control/upload/shutdown
  and binary extraction work in the QEMU Windows VM; VM captures currently have
  known TS packet loss and playback is not yet observed.
- No firmware, Elgato binaries/installers, decompiled code or traces in Git history.
- No flash-writing commands exist in the code; only reference-documented sequences
  are replayed.
- Failure messages include the libusb error name and init step index; firmware
  errors are distinguished from device errors.

Out of scope for M1:
- GUI/preview, virtual camera, OBS plug-in, macOS camera extension.
- Video/audio decoding, audio extraction, remuxing.
- 1080p30 output mode and 480p/1080i inputs (input detection/timing for the
  baseline 720p60/720p50/576p50 inputs is now included).
- Reconnect/recovery loops after unplug (retry manually first; policy later).
- B-frame/GOP research, HDCP (never); `--param` is only an advanced pass-through
  to documented encoder registers and remains unverified.

Baseline note: the verified source was 720p60, so M1 now includes the
`hd60-linux` input detection and derived 720p60 setup rather than requiring a
1080p source for the first hardware test.

## Risks and open questions

- mingw-w64 is installed and `hd60.exe` cross-builds. Windows has only been tested
  in a QEMU VM: control/upload/shutdown work, but VM captures still have TS packet
  loss; physical Windows hardware and lossless VM capture remain open.
- WinUSB driver binding is a manual Windows prerequisite and can interfere with
  Elgato's software; document clearly and provide revert steps.
- Windows behavior of libusb was exercised in a QEMU VM (enumeration, cold
  firmware upload, capture, Ctrl+C cleanup); VM capture packet loss remains
  unexplained and physical Windows hardware is untested.
- Firmware availability/hash: Elgato could change the 2.11.14 URL; we keep the
  hash and allow user-supplied extracted images. Never commit the package.
- Init sequence data is MIT-licensed in the references but originates from Elgato
  app traces; keep attribution notices and do not include raw traces.
- Hardware tests are driven by the user. Linux tests on 2027-01-01 and the QEMU
  Windows VM test on 2027-01-01 verified the subsets marked **[verified]**;
  all other claims stay **[reference]** or **[guessed]** until reproduced.

## References

- `hd60-macos`: https://github.com/fbritoferreira/hd60-macos — commit
  `344b704f6075bdbd6bcc3445bfd7ba67bbbc29d4`, MIT.
- `hd60-linux`: https://github.com/adorabledev/hd60-linux — commit
  `967d9fa7381c83743c4d25924741292778f493900b24177f590cb159db531c8f`, MIT.
- `elgato-gchd`: https://github.com/tolga9009/elgato-gchd — MIT, credited by both
  references for register groundwork and the processor-off handshake.
- libusb 1.0.30 (LGPL-2.1-or-later): official Windows binary release
  <https://github.com/libusb/libusb/releases/tag/v1.0.30>, downloaded outside the
  repo for the static Windows cross-build; not committed.
- Local study clones (outside this repo):
  `/media/vin/AIO/Projects/hd60-refs/hd60-macos`,
  `/media/vin/AIO/Projects/hd60-refs/hd60-linux`.
