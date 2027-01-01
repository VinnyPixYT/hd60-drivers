# hd60-drivers — agent instructions

Project: drivers and tools for the original Elgato Game Capture HD60
(USB `0fd9:005c`; not HD60 S/S+/X/Pro).

- Local repo: `/media/vin/AIO/Projects/hd60-drivers`
- Remote: `https://github.com/VinnyPixYT/hd60-drivers`
- Reference clones (read-only study copies, outside this repo):
  `/media/vin/AIO/Projects/hd60-refs/hd60-macos` (MIT),
  `/media/vin/AIO/Projects/hd60-refs/hd60-linux` (MIT)
- Plan: `docs/PLAN.md`; keep it updated and tag protocol claims.

## Project rules

- Never commit Elgato firmware, binaries, installers or decompiled code. Firmware is fetched/extracted on the user's machine.
- Credit reused code and keep its license notices.
- Mark protocol claims as verified on hardware, taken from a reference, or guessed.
- Do not run sudo or install/replace drivers, packages or udev rules; give me the commands instead.
- Never write to the device's flash. Only replay sequences documented in the references.
- You cannot see video output: give me the test command and wait for my result.
