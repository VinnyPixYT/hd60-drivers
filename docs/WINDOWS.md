# Windows (WinUSB) guide

Status: `hd60.exe` cross-compiles on Linux for x86-64 Windows, with libusb 1.0.30
statically linked. It has been tested **only in a QEMU Windows VM**
(Windows `10.0.26300.7674`, HD60 passed through with QEMU `usb-host`, bound to
WinUSB with Zadig), not on physical Windows hardware. In that VM these behaviors
worked: WinUSB enumeration/`detect` (high speed, four endpoints), cold upload of
the 1477-record tested firmware, auto 720p60 detection/reconfiguration from 1080p,
streaming, clean Ctrl+C shutdown, a second run without replugging that skipped
upload, and binary firmware stdout/stdin extraction. Playback inside Windows has
not been observed.

**Known issue (Windows VM captures):** raw captures made in the QEMU Windows VM
have MPEG-TS continuity errors / packet loss and FFmpeg decode errors. The loss
occurred with both xHCI and EHCI passthrough and with auto input and
`--input 720p60`; Linux direct captures on the same card/source had 0 continuity
errors. Raising in-flight bulk-IN transfers to 64 and moving file writes to a
16 MiB writer thread reduced but did not eliminate the loss (2027-01-01: two
60 s auto-input captures had 122 and 59 continuity errors). Root cause is not
proven; do not treat Windows VM captures as lossless yet. Only the original
**Elgato Game Capture HD60** (USB `0fd9:005c`) is supported, not HD60
S/S+/X/Pro.

## 1. Build `hd60.exe` on Linux

The build needs `x86_64-w64-mingw32-gcc` and the official libusb Windows release.
On the current Debian host, mingw-w64 is installed and the official libusb 1.0.30
binary archive is already extracted outside the repository at
`/media/vin/AIO/Projects/hd60-refs/libusb-1.0.30`.

To reproduce the download/extract from scratch:

```sh
cd /media/vin/AIO/Projects/hd60-refs
curl -fLO https://github.com/libusb/libusb/releases/download/v1.0.30/libusb-1.0.30.7z
echo "7fb1dfec805b97983763d7d0ae244320da12add1003d4249c96cc4d586398c79  libusb-1.0.30.7z" | sha256sum -c -
mkdir -p libusb-1.0.30
7z x -y -olibusb-1.0.30 libusb-1.0.30.7z include MinGW64/static
```

Then build from the repository root:

```sh
cd /media/vin/AIO/Projects/hd60-drivers
make windows
```

`make windows` uses `../hd60-refs/libusb-1.0.30` by default. To use another
extracted official libusb archive, pass its path:

```sh
make windows WIN_LIBUSB_DIR=/path/to/libusb-1.0.30
```

The build statically links `MinGW64/static/libusb-1.0.a` and the MinGW runtime, so
`hd60.exe` does not need `libusb-1.0.dll` or any other extra DLL. You can check:

```sh
file hd60.exe
x86_64-w64-mingw32-objdump -p hd60.exe | grep "DLL Name"
```

Expected imports are only Windows system DLLs (`KERNEL32.dll`, `msvcrt.dll`).
`hd60.exe` is untracked build output and is ignored by Git; copy it to the Windows
machine any way you like (USB drive, network share, etc.).

## 2. Copy the firmware from this Linux PC

Firmware is never committed to this repository. The tested image already on this
PC is 30,975 bytes with SHA-256:

```text
285bae6c7313fe12be513ca6c7a1c6790eb0ff8071a8e306170987004d941ebb
```

Check it and copy it to USB storage (or transfer it by SCP/network):

```sh
sha256sum "$HOME/.local/share/hd60/hd60-bridge.bin"
cp "$HOME/.local/share/hd60/hd60-bridge.bin" /media/<your-usb-drive>/hd60-bridge.bin
sync
```

On Windows, open PowerShell and copy it to the default firmware location used by
`hd60.exe` (`%LOCALAPPDATA%\hd60\hd60-bridge.bin`). Change `E:\` to your USB drive
or the folder where you saved the file:

```powershell
$src = "E:\hd60-bridge.bin"
$fwDir = Join-Path $env:LOCALAPPDATA "hd60"
New-Item -ItemType Directory -Force -Path $fwDir | Out-Null
Copy-Item -LiteralPath $src -Destination (Join-Path $fwDir "hd60-bridge.bin")
certutil -hashfile (Join-Path $fwDir "hd60-bridge.bin") SHA256
```

The SHA-256 printed by `certutil` must match the hash above (case does not
matter). If you keep the file elsewhere, pass `--firmware <path>` to `hd60.exe`.

## 3. Bind WinUSB with Zadig (one-time, card only)

Windows does not have a built-in driver for this card's vendor interface. libusb
uses the **WinUSB** backend, so interface 0 must be bound to WinUSB first. This is
an administrator action on your Windows machine; this project does not install a
driver or change your system.

1. Close Elgato Game Capture HD, OBS, and any other app that might be using the
   card. Quit `hd60.exe` if it is running. Unplug the HD60 and plug it into a
   **rear USB port** on the PC (the card needs USB high speed; front hubs often
   fail).
2. Download Zadig from the official site <https://zadig.akeo.ie/> and run it as
   administrator.
3. In Zadig, enable **Options → List All Devices**.
4. In the device dropdown, select **only** the entry whose USB ID is
   **`0FD9 005C`** (it may be named "Elgato Game Capture HD60" or a generic USB
   device). Check the USB ID shown by Zadig before continuing. **Do not select a
   USB hub, keyboard, mouse, another Elgato model, or any other device.**
5. Set the target driver to **WinUSB** and click **Replace Driver** (or **Install
   Driver**). Wait for installation to finish, then close Zadig.
6. Unplug and replug the HD60 if Zadig asks (or to be safe). You only need to do
   this once per Windows install.

If `hd60.exe detect` cannot open the card, the card may still be using its old
driver: rerun Zadig, confirm the `0FD9 005C` entry shows WinUSB, and replug. Do
not run Elgato's software or another capture program at the same time; only one
program can claim interface 0.

## 4. Test commands (PowerShell)

Run from the folder containing `hd60.exe`. Use an HDMI 720p60 source for the first
test, matching the Linux hardware test. The default `--firmware` path is the one
created in section 2.

```powershell
.\hd60.exe --version

# Read-only: no firmware upload or card state change.
# Expect: found HD60 0fd9:005c, high speed, interface 0 with endpoints
# 0x01, 0x81, 0x82, 0x83, and bridge firmware running or not running.
.\hd60.exe detect
```

For a cold firmware-upload test, fully power-cycle/replug the card and run
`detect` again; it should report the bridge firmware is not running (request
`0x02` stalled). If it says running, the firmware is still in RAM from an earlier
session and capture will skip the upload.

```powershell
New-Item -ItemType Directory -Force -Path "$env:USERPROFILE\hd60-captures" | Out-Null

.\hd60.exe capture -o "$env:USERPROFILE\hd60-captures\windows.ts" -v
# Wait about 10 seconds, then press Ctrl+C once.
# Expect firmware upload (on a cold card), input detection, streaming, then a
# clean "stopped after ... bytes written" message and exit code 0.
echo "exit code: $LASTEXITCODE"

Get-Item "$env:USERPROFILE\hd60-captures\windows.ts" | Select-Object Length
```

If you stored the firmware elsewhere, add
`--firmware "$env:LOCALAPPDATA\hd60\hd60-bridge.bin"` or your own path. The
default `--input auto` measures the input, reconfigures from the initial 1080p
setup if needed, and checks again during streaming; `--input 720p60` skips input
detection for comparison.

Capture writes through a background writer thread with a bounded 16 MiB ring
buffer and does not flush after every chunk. Ctrl+C drains and flushes the queue;
a ring overflow aborts with an error instead of silently dropping data. Every
capture prints an exit stats line with `max_write_ms`, `peak_buffer_bytes`,
`overflow_count`, `write_errors`, `failed_usb_transfers`, `short_usb_transfers`
and `max_usb_event_gap_ms` (the last measures end-of-call to next-call gaps in the
streaming `libusb_handle_events` loop; shutdown cancellation is excluded).

Run a second capture without replugging the card. It should say the bridge
firmware is already running, skip the upload, stream, and shut down cleanly on
Ctrl+C again:

```powershell
.\hd60.exe capture -o "$env:USERPROFILE\hd60-captures\windows2.ts" -v
echo "exit code: $LASTEXITCODE"
```

Inspect the captures (FFmpeg is optional; if not installed, check the file sizes
and play the `.ts` file in VLC/OBS/FFplay and confirm picture and sound):

```powershell
ffprobe -v error -show_entries stream=codec_name,profile,width,height,r_frame_rate,sample_rate,channels -of default=nw=1 "$env:USERPROFILE\hd60-captures\windows.ts"
ffprobe -v error -show_entries format=duration,size -of default=nw=1 "$env:USERPROFILE\hd60-captures\windows.ts"
```

For the 720p60 source, expect H.264 High, 1280×720 at `60000/1001` (59.94 fps),
plus MPEG-1 Layer II (MP2) audio at 48 kHz stereo. The Linux test produced roughly
25 MB in 10 seconds (bitrate depends on the picture). `ffmpeg -v error -i <file>
-f null -` is expected to show one H.264 error at the very end, like the Linux and
baseline captures; please report if Windows behaves differently.

Optional checks for binary firmware output and stdin/stdout mode:

```powershell
.\hd60.exe firmware extract "$env:LOCALAPPDATA\hd60\hd60-bridge.bin" -o "$env:USERPROFILE\hd60-captures\fw-copy.bin"
# Use single-quoted cmd.exe commands here so PowerShell does not translate bytes as text.
cmd /c 'hd60.exe firmware extract "%LOCALAPPDATA%\hd60\hd60-bridge.bin" -o - > "%USERPROFILE%\hd60-captures\fw-pipe.bin"'
cmd /c 'type "%LOCALAPPDATA%\hd60\hd60-bridge.bin" | hd60.exe firmware extract - -o "%USERPROFILE%\hd60-captures\fw-stdin.bin"'
certutil -hashfile "$env:USERPROFILE\hd60-captures\fw-copy.bin" SHA256
certutil -hashfile "$env:USERPROFILE\hd60-captures\fw-pipe.bin" SHA256
certutil -hashfile "$env:USERPROFILE\hd60-captures\fw-stdin.bin" SHA256
```

All three output files must have the same SHA-256 as the original firmware. When
writing to stdout with `-o -`, the status message goes to stderr so stdout stays a
clean binary copy; stdin/stdout are switched to binary mode on Windows.

## 5. Revert WinUSB

There is no installer from this project; WinUSB is a driver package bound to the
card by Zadig. To give the card back to Windows/Elgato:

1. Close `hd60.exe`, Zadig, Elgato Game Capture HD, OBS, and any other capture
   program. Unplug the HD60.
2. Open **Device Manager** (right-click Start → Device Manager), plug the card
   back in, and find it. If needed enable **View → Show hidden devices**. Confirm
   the device's hardware IDs under **Properties → Details → Hardware Ids** contain
   `USB\VID_0FD9&PID_005C`; it may appear under "Universal Serial Bus devices" or
   another category depending on the driver installed.
3. Right-click that device only and choose **Uninstall device**. If a checkbox
   such as **Delete the driver software for this device** or **Attempt to remove
   the driver for this device** appears, tick it, then confirm. Do **not** remove
   drivers for any other device.
4. Unplug and replug the HD60. Windows will re-enumerate it with its default
   driver. If you want Elgato's original software/driver back, reinstall or repair
   **Game Capture HD** from Elgato and replug the card again.
5. If the card does not appear correctly after replugging, reboot Windows and
   repeat the uninstall/replug, or reinstall Game Capture HD. Zadig's driver can
   then be selected again later if you want to retest `hd60.exe`.

## 6. If a test fails, report

Please report the Windows version, `hd60.exe detect` output, the complete `-v`
capture log, exit codes, file sizes, `ffprobe` output, and what you saw/heard in
the playback. Whether Ctrl+C stopped cleanly and whether the second run skipped
the firmware upload are the most important Windows-specific results. Do not
publish firmware files or large captures in an issue.
