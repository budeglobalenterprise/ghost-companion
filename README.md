# Ghost Companion · Debug build (ESP32-S3-BOX-3)

Open-source **Debug build** firmware for an ESP32-S3-BOX-3 desk companion that helps you get unstuck on a bug, run focus sessions, manage daily reminders, and talk to an optional local/cloud AI server.

> **Scope:** This repository contains the **Debug build** firmware only.
> - **Module 21** (rover control, SOS, Arcade, Red Chip, Flirt) is a **separate firmware**.
> - The **owner dashboard** is a separate private project (commercial starter licence; excluded).
> - **No recorded voices are bundled.** This public build compiles and runs pack-independent host tests without `device/voices/pack.bin`. See [Voice packs](#voice-packs) below.
> - **Related repos (pending until published):** [Zeus Dogfight](https://github.com/BUDEGlobalEnterprise/zeus-dogfight) · [Ares Arcade](https://github.com/BUDEGlobalEnterprise/ares-arcade) · [Public Build Log](https://aravind-govindhasamy.github.io/gfg-codex-build-log/)

![Ghost Companion faces rendered on PC by the firmware drawing code](device/assets/ghost.png)

*PC renders drawn by `device/test/preview.cpp` and `device/tools/screens.py` (not photos of the box).*

## Quick start (host tests)

Host checks require **no hardware, no Wi-Fi, and no voice pack**:

```powershell
# Windows (Visual Studio Build Tools + Python 3.10+ + cJSON source in build/cJSON)
python tools/check.py
```

Or run the Python updater tests alone (cross-platform, standard library only):

```sh
cd device
python -m unittest discover -s test -p test_update.py
```

## Firmware build (ESP-IDF 5.5)

In an **ESP-IDF 5.5** PowerShell prompt targeting `esp32s3`:

```powershell
.\device\tools\office-check.ps1
```

Without `device/voices/pack.bin`, CMake prints a warning and skips flashing the `voice` partition. The firmware boots offline and logs `"No voices on the box"` if the partition is empty. **ESP-IDF 5.5 was not installed in the environment used to prepare this public copy, so the ESP-IDF build is NOT VERIFIED here.**

> **Flash safety:** `device/update.cmd` can write flash and start a USB clock watcher. Do not run it without verifying the 16 MB partition layout (`device/firmware/partitions.csv`) and taking a full board backup.

## Controls (on the BOX-3)

- **Menu:** tap the three lines at the bottom left, long-press the face, or press the red circle.
- **Navigation:** arrow goes back, `×` returns to the ghost face.
- **Debug guide:** `Home → Mentor → Debug` (five offline prompts: Expect, Observe, Trace, Try, Reflect).
- **Sensors:** `Home → Room → Sensors` (shows readings from an optional SENSOR dock, or dashes when absent).
- **Volume:** boots at volume `0`.
- **Voice / Chat:** tap the ghost or open `Home → Chat` (requires a voice pack for recorded clips, and an optional OpenAI-compatible server for free talk; set **Answers to → Phrases only** to keep everything local).

## Folder map

```text
device/
  assets/               PC-rendered screen sheets (ghost, pages, mentor, after-hours)
  firmware/
    CMakeLists.txt      ESP-IDF project (voice merge guarded when sources are absent)
    dependencies.lock   Tested ESP-IDF component versions
    partitions.csv      16 MB ESP32-S3-BOX-3 partition layout
    sdkconfig.defaults  ESP32-S3 / PSRAM / Wi-Fi / MultiNet 7 defaults
    main/               Firmware C/C++ sources, headers, font.h, anedya_ca.pem
  lines.txt             Dialogue and phrase list (text only; no audio bundled)
  test/                 brain_test.cpp, preview.cpp, portrait.cpp, test_update.py
  tools/                office-check.ps1, pairing.py, screens.py, talk.py, test-device.cmd, update.py
  update.cmd            Guarded Windows updater launcher
tools/
  check.py              Device-only host check runner
THIRD_PARTY_OFL_MONTSERRAT.txt
```

See [device/README.md](device/README.md) for full details on daily routines, screens, optional CircuitDigest Cloud MQTT keys, and upstream hardware test history.

## Voice packs

The original recorded voice packs (`device/voices/pack.bin`, `device/voices/extra.bin`), `merge.py`, `record.py`, and the earlier `originals/` projects are **not included** in this public repository.

- **Without a pack:** `device/firmware/CMakeLists.txt` warns and skips flashing `voice`. `device/tools/update.py` skips `voice` and will not erase an existing voice partition on a board. `brain_test` runs all pack-independent checks and prints `SKIPPED: voice-pack tests`.
- **With a pack:** place a compatible `CALM` v1 pack at `device/voices/pack.bin` and pass it explicitly to `brain_test voices/pack.bin`.
- Generating a self-contained contributor voice pack from `device/lines.txt` is listed as a good first issue in [CONTRIBUTING.md](CONTRIBUTING.md).

## Verification status & known limits

- **PC updater tests (`test_update.py`):** runnable offline with Python stdlib.
- **PC C++ tests (`brain_test.cpp`):** pack-independent suites pass when `cJSON` is available; voice-pack suites are **SKIPPED** without `pack.bin`.
- **ESP-IDF 5.5 build:** **NOT VERIFIED** in this extraction environment (ESP-IDF 5.5 not installed).
- **Hardware checks (carried over as unverified from upstream `device/README.md`):**
  - Water every hour, counting glasses and focus, Copy me, new phrases, and Contest page: **Not tried by hand yet**.
  - OpenAI cloud free talk (`https://api.openai.com/v1`): **Not tested**.
  - Real voices, room noise, and the box's microphone: **Untested**.
  - Physical display and touch, audio playback, spoken commands, buttons, microphone mute, free memory with both TLS clients, certificate validation, reconnection after outages, and alert-free operation: **Still to test**.
  - Physical demonstration of this extracted Debug build: **Pending**.

## Credits & licence

Our source code is licensed under the **MIT License** — see [LICENSE](LICENSE). Trademarks and brand names (`Bude Made`, `BUDE Global Enterprise`, `CircuitDigest`, `Anedya`, `Espressif`) are excluded from the MIT grant.

- **Montserrat Medium** (`device/firmware/main/font.h`): SIL Open Font License 1.1 — see [THIRD_PARTY_OFL_MONTSERRAT.txt](THIRD_PARTY_OFL_MONTSERRAT.txt).
- **Anedya Root CA 3** (`device/firmware/main/anedya_ca.pem`): public TLS root certificate.
- **ESP-IDF components** listed in `device/firmware/main/idf_component.yml`.
- Build with Codex journal: https://aravind-govindhasamy.github.io/gfg-codex-build-log/
