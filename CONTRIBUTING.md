# Contributing to Ghost Companion (Debug build)

Thanks for your interest in contributing to the **Ghost Companion** Debug build firmware!

## Important scope note

- This repository contains the **Debug build** firmware for ESP32-S3-BOX-3 only.
- **Module 21** (rover control, SOS, Arcade, Red Chip, Flirt) is a separate firmware.
- The **owner dashboard** (`admin/`) is a separate private project and is excluded here because it uses a commercial starter licence.
- **No recorded voice packs** are bundled in this public repository.

## Setup

### Host tests (Windows)
- Python 3.10+
- Visual Studio Build Tools (Desktop development with C++) for `cl.exe`
- `cJSON` source files (`cJSON.c` and `cJSON.h`) at `..\build\cJSON` relative to `device/` (i.e. `build/cJSON/`), or from `%IDF_PATH%\components\json\cJSON`, or `device\firmware\managed_components\espressif__cjson\cJSON`.

Run:

```powershell
python tools/check.py
```

Or run each suite individually:

```powershell
cd device
python -m unittest discover -s test -p test_update.py
.\tools\test-device.cmd
```

### Host tests (Linux / macOS)

```sh
cd device
python3 -m unittest discover -s test -p test_update.py
cd ..
g++ -O2 -std=c++17 -Idevice/firmware/main -Ibuild/cJSON \
  device/test/brain_test.cpp device/firmware/main/menu.cpp build/cJSON/cJSON.c \
  -o build/brain
./build/brain
```

Without a voice pack argument, `brain_test` runs all pack-independent tests and prints `SKIPPED: voice-pack tests`. Passing a path to a missing or invalid `pack.bin` still fails.

### ESP32-S3 firmware build
- Requires **ESP-IDF 5.5** targeting `esp32s3`.
- In an ESP-IDF 5.5 PowerShell prompt:

```powershell
.\device\tools\office-check.ps1
```

Without `device/voices/pack.bin`, CMake prints a warning and skips flashing the `voice` partition.

## How to propose a change

1. Fork the repository and create a branch from `main`.
2. Never commit pairing images (`pairing.bin`), device keys, Wi-Fi credentials, raw logs, backups, voice packs from private sources, or commercial starter code.
3. Run the host tests (and an ESP-IDF 5.5 build if you have it) before opening a PR.
4. Clearly distinguish host tests, PC renders, compile-only checks, and real hardware runs in your PR description.

## Good first issues

These come from real gaps in this codebase:

1. **Create a voice pack contributors can generate themselves** — `voices/pack.bin`, `voices/extra.bin`, `merge.py`, `record.py`, and the original `make_voices.py` are excluded from this public repo. Add a standalone open-source script that reads `device/lines.txt`, documents the 16-byte `Clip` / `CALM` binary format expected by `brain.h`, and generates a minimal valid `device/voices/pack.bin` (even silent/tone test clips or local TTS) so anyone can test voice flows.
2. **Add a clean `--allow-no-voice` flag to `device/tools/update.py`** — `update.py`'s `images()` now accepts builds without a `voice` partition image, but `boot()` still requires `"lines,"` and rejects `"No voices on the box"`. Add an explicit flag for fresh boards without an existing voice partition.
3. **Add unit tests for `device/tools/talk.py` and `device/tools/pairing.py` URL validation** — `pairing.py`'s `api_url()` and `talk.py`'s `constant()` parser have no Python unit tests yet (only `update.py` is tested in `test_update.py`).
4. **Update `device/tools/test-device.cmd` for CMake / Ninja / GCC or a portable Makefile** — Currently `test-device.cmd` only invokes MSVC `cl.exe`, while CI uses `g++`. A cross-platform test script or CMake host target would make local runs easier on Linux and macOS.
5. **Document the hardware verification checklist for the Debug build** — Convert the unverified items in `device/README.md` (cold starts at volume zero, touch runs, physical mic mute, TLS reconnection, SENSOR dock readings) into a reproducible test template under `docs/`.
