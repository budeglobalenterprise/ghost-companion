# 21 · Ghost Companion for ESP32-S3-BOX-3 (Debug build, public source)

> **Public copy notice:** This is the **Debug build** firmware source. It contains **no recorded voice packs** (`voices/pack.bin`, `voices/extra.bin`, `merge.py`, `record.py` and the earlier `originals/` projects are excluded). **Module 21** is a separate firmware. The hardware results recorded below describe the upstream build before public extraction; physical verification of this extracted build remains open.

Adapted from Jetson_Projects module 21 at 2aa6bb1 (private source). The hardware results below describe the upstream build. This copy retains silent boot and additional Wi-Fi memory settings. Recheck it on hardware after building.

This firmware combines Calm Ghost's local reminders, breathing and focus sessions with 32 selected playful ghost recordings and motion reactions. Try “play mode”, “calm mode” and “ask the ghost”. It boots offline. HTTPS, CircuitDigest Cloud MQTT and free talk through your own server are independently optional. The admin service lives in a separate project.

It is our entry for [Build with Codex](https://www.geeksforgeeks.org/build-with-codex), a contest by GeeksforGeeks with OpenAI. The **Contest** button on Home says so on the box, and a line on Home names it every other minute.

![The ghost: talking, comforting, idle, breathing, asleep, in a focus session and listening](assets/ghost.png)

## What works, and how we know

All of this is from 2026-12-28. Times are IST.

| What | Result | Where it was tried |
| --- | --- | --- |
| Firmware on the box | This version was flashed at 18:09. It booted with 505 recordings and 328 phrases, kept its pairing, joined Wi-Fi and the cloud, and draws 17 to 30 pictures a second | BOX-3, boot log |
| Room controlled through the cloud | Light, colour, fan, fan speed and plug changed between 17:26 and 17:27, and the box reported each new state | BOX-3, cloud history |
| CircuitDigest AI assistant | "Turn on the room light" at 17:59:55. The box reported light on at 17:59:56 and set the lamp to 85 % itself | BOX-3, real assistant and cloud |
| WhatsApp assistant | "Set the ghost's fan speed to 2" at 18:00:03. The box reported 2 at 18:00:05. The bot's own code ran on a PC, no WhatsApp message was sent | BOX-3, without the WhatsApp leg |
| MCP through the bridge that Codex uses | Fan speed 3 at 18:00:13. The box reported 3 at 18:00:15. The bridge ran against a local copy of the MCP server, started by a test client, not by Codex | BOX-3, without Codex and its sign-in |
| ChatGPT over MCP | A signed-in ChatGPT connection listed the devices and read this box's summary and variables at 15:00. It has not switched anything yet | Live MCP server, call log |
| Free talk with the Jetson | Four of four synthetic questions understood, 3.3 to 4.6 seconds to an answer. 22 of 23 typed requests gave the expected actions | PC to the real Jetson |
| Volume by the CircuitDigest AI assistant | "Set the volume to 40" at 18:12:48. The box reported 40 at 18:12:49 | BOX-3, real assistant and cloud |
| Daily numbers and sensors in the cloud | Loudness, touches, movements, glasses, focus minutes and streak arrived at 18:10. The last five were 0 just after the restart. No readings from a SENSOR dock | BOX-3, cloud history |
| Water every hour, counting glasses and focus, Copy me, the new phrases, Contest page | Passed the PC tests and is on the box | **Not tried by hand yet** |

The cloud writes down a command as soon as it is sent, so a new value alone proves nothing. We counted a control as working only when the box answered with its whole room, including values that nobody had sent. After the test the room was put back as it was.

## Update an existing companion

On the office laptop, connect the box and double-click **[update.cmd](update.cmd)**. Keep USB connected through the boot checks. The launcher finds the installed ESP-IDF 5.5 environment and Visual Studio C++ tools. It runs the PC tests, renders the screen preview in `build/faces.ppm`, merges the voices and builds for ESP32-S3. The dependency lock records the tested component versions.

The updater selects a single native USB Serial/JTAG board and checks its identity, chip, flash capacity, app name and partition layout. It compares flash checksums and skips identical images. Before writing changes it verifies a full 16 MB backup in `~/.ghost-companion/backups/`. Keep backups private because they can contain credentials. The updater never writes the settings or pairing partitions and never installs a pairing file from the laptop. It verifies pairing before resetting the box, then checks the clock, voice pack, speech model, display loop and audio task.

Leave the window open for offline clock sync on USB reconnects. The watcher waits for the same device and its boot message, sends local time and releases the port. It never reflashes on reconnect. Close the window any time. No service or scheduled task is installed.

For a single update without the watcher, or to run the tests and build without a board, use the following commands from the repository root.

```powershell
.\device\update.cmd --port COM9
.\device\update.cmd --check
```

## Daily routine

On the first upgrade, Auto fills the default, disabled slots below. It preserves enabled reminders, customized times and today's completion marks. **My day → Auto** toggles the automatic reminders together. Green times follow Auto. Editing a time makes it yours and turning off Auto leaves it alone. The home screen shows the next scheduled task alongside the clock.

| Time | Task |
| --- | --- |
| 12:30 | Meal |
| 17:30 | Walk |
| 20:30 | Tidy |

**Water** repeats. Switch it on in My day and choose how often, from every 30 minutes to every 4 hours. It starts at one hour. **Done** starts the next hour from that moment, **Later** asks again in ten minutes. Without an answer it asks three times, ten minutes apart, and then waits a full interval. It is silent from 22:00 to 7:00, and during a focus session or quiet time it waits and asks afterwards. My day shows today's glasses next to Water. Every **Done** adds one, and so does saying "I drank water", also when no reminder is on the screen. The count starts again at midnight. A water time set before this version becomes every hour. **Settings → Water and stretch** is separate: a passing remark without Done or Later.

Automatic reminders wait up to 15 minutes for a break in conversation, focus or quiet time. They skip the night and wait while the optional dock reports you away. Each sounds once. **Done** checks it off for today, **Later** tries again in ten minutes, and “stop” dismisses it for the day. Manually scheduled tasks keep their existing retry behavior. Medicine is always manual.

Paired boxes prefer network time with the saved UTC offset. During the first minute after boot the updater can supply local time over USB. USB time only drives local reminders and the display. After a complete power loss without a network or a connected clock watcher, time-based reminders wait for a valid clock. You can still set it in My day.

## Screens

In this contest build, open **Mentor > Debug** for the five-step offline guide or **Room > Sensors** for live readings when hardware is attached. See the [Debug build walkthrough](https://aravind-govindhasamy.github.io/gfg-codex-build-log/) in the public journal.

![Home, Contest, Room, Chat, Focus, Check in, Mentor, Progress, My day, Support and the two Settings pages](assets/pages.png)

These pictures are drawn on a PC by the firmware's own drawing code, with example data. They are not photos of the box. After a change, run `update.cmd --check` and then `python tools/screens.py`.

The three lines at the bottom left, a long press or the red circle open Home. The arrow leads back to it and the cross returns to the ghost.

| Screen | What it does |
| --- | --- |
| Home | Time, next task, focus minutes against the daily goal and a line for the day |
| Contest | What the contest is, with buttons to the room and to a conversation |
| Chat | What it heard, its answer, the connection state, **Talk to me** and **Copy me** |
| Room | A simulated room with lamp, fan and monitor, four colours, four scenes and **With focus** |
| Focus | Sessions of 15, 25, 45 or 60 minutes. The ghost sits inside a ring that empties as time passes |
| Check in | Low, okay or good energy. Suggests a session length, or breathing |
| Mentor | Short work advice, a new card each day. Buttons lead to the recorded help for being stuck, deciding and overload |
| Progress | Focus minutes for the last seven days, streak and total |
| My day, Support | Reminders and the recorded conversations, as before |
| Settings | Two pages: companion and device. Includes the daily focus goal and three colour themes for the pages |

During a session tap **Drifted** when your attention wanders. It only counts, without a sound. Tap the time left to end the session early. Whole minutes still count. The box cannot see whether you are working, so the numbers are the time you set aside and the drifts you noted.

The recordings name twenty five minutes. Other lengths therefore start without a spoken line and end with the timer reminder. Mentor cards and daily lines are text only. A restart during a session loses that session. Focus history stays on the box in its own record. Only today's minutes and the streak go to the cloud, if you pair it. Edit the texts in `firmware/main/habits.h`. The PC tests check that they fit the screen.

## Talking to it

Tap the ghost or say "hey ghost". A tone sounds and it listens for 8 seconds. It answers, then listens again. "Stop", silence, two misses in a row or 12 turns end the conversation. Speech outside a conversation gets no answer. During a focus session or in play mode a tap keeps its earlier meaning.

1. **Known phrases** are recognised on the box, offline and without a tap. Examples are "lights on", "dim the lights", "fan speed two", "faster", "everything off" and "focus with me". Single words such as "lights", "stuck" or "tired" need a tap first, because they also turn up in other people's talk.
2. **Anything else** goes to the server that you set up. It returns text, a short answer and a voice. Answers can change the room, the volume and the screen brightness, start a focus session, breathing or a timer. The box checks every value and carries out nothing if one is wrong.
3. **Without a server** it says that it did not catch that.

Words about suicide or self-harm open the help card with the phone numbers. The box checks the transcript for them before anything reaches the chat model. The check is a word list, so it can miss other wording.

### Copy me

**Chat → Copy me**, or "copy what I say", makes it repeat what you say in a small, high voice, up to 8 seconds at a time. It works without a network and the recording never leaves the box. Known phrases are copied instead of obeyed, except "stop", which ends it, and a call for help. It also ends after 20 seconds of silence or 40 turns. The voice is higher and faster by the same amount. "Copy me" itself needs a tap first, because colleagues say it about e-mail. Change `SQUEAK` in `firmware/main/talk.h` to adjust it.

It reacts to touch and movement as well: poke, stroke, shake, spin, lift, tilt, knock, clap or laugh.

After a complete focus session it offers a five minute break. **With focus** on the Room page sets the Focus scene when a session starts and restores the room afterwards, unless you changed something meanwhile. The room is a simulation. No real lamp or fan is switched.

### Set up free talk

The box makes three OpenAI-compatible calls, `/audio/transcriptions`, `/chat/completions` with a JSON schema, and `/audio/speech` with WAV output. On our Jetson, a private speech-API module (not included here) serves the first and last with Whisper `base.en` and a Piper voice, and llama-server serves Qwen3-VL-4B. Any OpenAI-compatible server can be substituted.

```bash
# On the Jetson. speech-api is a user service and starts with the desktop login.
systemctl --user status speech-api
# Qwen has to run as well. The native build has no HTTPS, so give it files instead of -hf.
D=$(ls -d ~/.cache/llama.cpp/models--Qwen--Qwen3-VL-4B-Instruct-GGUF/snapshots/*/ | head -1)
LLAMA_API_KEY=<vlm.api_key> ~/llama.cpp/build/bin/llama-server -m ${D}Qwen3VL-4B-Instruct-Q4_K_M.gguf \
  --mmproj ${D}mmproj-Qwen3VL-4B-Instruct-Q8_0.gguf -c 4096 --image-max-tokens 512 --cache-ram 0 -ngl 99 --host 0.0.0.0 --port 8080
```

Test the server from the PC with a recording or a text. The keys come from `config/device_secrets.json` (`speech.api_key`, `vlm.api_key`).

```powershell
python device/tools/talk.py question.wav
python device/tools/talk.py --text "make it a bit darker"
```

Then run `tools/pairing.py` as described below and answer yes to free talk. Give the Jetson a fixed address in the router first, because the box stores it.

**To use OpenAI later**, create a new pairing image with `https://api.openai.com/v1` for both addresses, your key, and model names and a voice from OpenAI's current list. The firmware stays the same. This path has not been tested, costs money and sends the recordings to OpenAI.

### What leaves the box

Recordings leave only during a conversation, and only for speech that is not a known phrase. The request also carries the time, next reminder, focus minutes, energy and room state. The last six turns stay in memory and are never saved. Set **Settings → Answers to → Phrases only** to keep everything on the box. Plain HTTP is accepted only for private network addresses. There, the recording and the key travel unencrypted on your Wi-Fi.

### Voice lines

`lines.txt` holds this module's phrase and prompt text. The original voice packs and generator scripts (`record.py`, `merge.py`, `originals/`) are not included in this public repository. Without `device/voices/pack.bin`, the firmware builds cleanly with a CMake warning and skips flashing the voice partition.

## Control it with an AI assistant

The box needs no extra firmware for this. An assistant sets the same variables as the dashboard, so the box checks every value and ignores what is out of range. All of them work on the CircuitDigest Cloud account that owns the box. Try:

- "Turn on the ghost's room light and set the fan to 2"
- "Set the ghost's screen brightness to 40"
- "How many glasses of water did I have today?"

**CircuitDigest AI assistant.** Open it in the IoT dashboard and ask. There is nothing to set up.

**WhatsApp.** Verify your number under WhatsApp in CircuitDigest Cloud, then write to the assistant from that number. The WhatsApp bot page has the link. Each answer counts towards the WhatsApp quota.

**ChatGPT.** In the connector settings turn on developer mode, create a connector with the address `https://www.circuitdigest.cloud/mcp`, choose OAuth and sign in to CircuitDigest. ChatGPT needs a paid plan for this.

**Codex.** Node.js is required. Add this to `~/.codex/config.toml` and restart Codex. A browser window opens for the CircuitDigest sign-in.

```toml
[mcp_servers.circuitdigest]
command = "npx"
args = ["-y", "mcp-remote", "https://www.circuitdigest.cloud/mcp"]
startup_timeout_sec = 60
```

On Windows, use `command = "cmd"` and put `"/c", "npx"` at the start of `args` if Codex cannot find npx. The bridge is necessary because the server offers MCP over SSE, while Codex expects streamable HTTP when it is given an address.

An MCP connection reaches every device in the account, not only this one. It can also send messages and change automations. Leave the approval prompt for changes switched on.

## Build on the office laptop

This public copy has no voice packs (`originals/` and `voices/*.bin` are excluded). When `device/voices/pack.bin` is absent, CMake prints a warning and skips flashing the voice partition. If you supply your own compatible `device/voices/pack.bin`, CMake flashes it to the `voice` partition.

From the repository root in your existing ESP-IDF 5.5 PowerShell run the following build-only check.

```powershell
.\device\tools\office-check.ps1
```

Use a short checkout path. This script sets esp32s3, builds and reports size without flashing. Managed components may download during the build. To run just the PC tests in a Windows developer shell use `device\tools\test-device.cmd`. Neither the PC suite nor a compile-only test exercises real network traffic.

**The 16 MB flash layout differs from modules 17 and 18.** Back up the board or use a spare before a full flash. Check firmware/partitions.csv and generated offsets. The model starts at 0x410000, the voice pack at 0x6C0000 and pairing at 0xFFA000. An app-only flash is unsuitable when changing layouts. Test offline first.

## Optional CircuitDigest Cloud

1. Create a dedicated MQTT device for this companion. Assign the following numeric variables using the exact catalog keys. Setpoints 1, 2 and 4 control the box itself. They are immediate controls. A later profile revision or local choice can replace the mode.
2. Run `python device/tools/pairing.py` in the office ESP-IDF shell. Leave the HTTPS field blank for MQTT only. Choose MQTT, then enter the MQTT node ID, region and device connection key from CircuitDigest. Keep account API keys off the box. For HTTPS only, skip MQTT. Set UTC offset minutes, e.g. 330 in India.
3. The tool produces a private, unencrypted development image in `~/.ghost-companion/pairing.bin`. Keep it out of Git. On a verified development board with this exact layout, write that 0x6000-byte image to the pairing partition at 0xFFA000 using your installed esptool. Reset the board. Wi-Fi, network time and a verified TLS connection are required. Erase or replace the pairing data on transfer. Production deployments need protected credential storage.
4. Use a chart for RSSI, value widgets for uptime and actual state, a two-position selector for mode and a slider for brightness. Compare the next sample with the command. A broker dispatch alone does not prove a command ran.

| Key | Direction | Meaning |
| --- | --- | --- |
| analog-input-1 | input | Wi-Fi RSSI in dBm |
| count-1 | input | Minutes since boot |
| percentage-1 | input | Configured brightness, 10–100 |
| level-1 | input | Actual selected personality, 0 calm or 1 playful |
| setpoint-1 | output | Request 0 calm or 1 playful |
| setpoint-2 | output | Request integer brightness 10–100 |
| setpoint-4 | both | Volume, integer 0–100 |
| light-1 | both | Room light, 0 or 1 |
| percentage-2 | both | Room light brightness, 0–100 |
| color-1 | both | Room light colour. The box takes the nearest of warm, white, blue and green |
| fan-1 | both | Room fan, 0 or 1 |
| setpoint-3 | both | Room fan speed, 0–3 |
| relay-1 | both | Desk plug, 0 or 1 |
| temperature-1 | input | Room temperature in °C, with the SENSOR dock |
| humidity-1 | input | Humidity in percent, with the SENSOR dock |
| motion-1 | input | 1 while the dock's radar has seen movement in the last three minutes |
| analog-input-2 | input | How loud the room is, in decibels without calibration. Compare values, do not quote them |
| count-2 | input | Touches since boot |
| count-3 | input | Movements it reacted to since boot, such as shakes, lifts and knocks |
| count-4 | input | Glasses of water today |
| count-5 | input | Whole focus minutes today, counted when a session ends |
| level-2 | input | Days in a row with a focus session |

The six room keys are optional and belong to the simulated room. The box sends a changed room at most every five seconds. They worked with the live cloud on 2026-12-28, see the table at the top.

The sensor keys and the volume go out together, at most every 10 seconds after a change and otherwise every 5 minutes. A change in loudness alone does not count as a change. Without the dock its three keys are left out, and without a valid clock the three daily ones. `motion-1` tells whoever can see the dashboard if somebody is near the box, so think before you share it.

MQTT uses the repository's Anedya Root CA 3 on port 8883, the node ID as client and username, and the individual connection key as password. A single four-point batch is scheduled on first connection and every 30 minutes of uptime. Heartbeats are separate, every 60 seconds while connected. Reboots can add samples. No MQTT allowance was returned by the account usage tool, so check provider billing before running continuously. No audio, typed notes, task times or API credentials are in telemetry. The glasses, focus minutes and streak are personal habits, so think before you share a dashboard with them. No alert, automation or paid message runs from this module.

## Checks before regular use

Later on 2026-12-28 the Contest page, Copy me, repeating water reminders with the count of glasses, the phrases for water and copying, volume and screen brightness by free talk, and the sensor and daily keys passed the PC tests and an ESP32-S3 build, and were flashed to the BOX-3 at 18:09. The boot check passed and the cloud values arrived, see the table at the top. Touch, speech and the reminders of this version have not been tried by hand, and the server's model has not been asked for the new volume and screen actions.

On 2026-12-28 the updater passed seven PC tests and the C++ suite. A paired BOX-3 on COM9 kept its five existing reminder times, added meal and tidy, and accepted the laptop clock. A 45-second boot check confirmed speech model loading, Wi-Fi startup, display updates and audio processing. Physical USB reconnects still need testing.

The office test confirmed network time, MQTT login and a broker acknowledgment for the four readings. The dashboard initially listed zero variables. At 15:00 IST on 2026-12-28, CircuitDigest Cloud showed all four inputs with readings from 14:55 IST. The two control outputs were absent. Logs show the queued message ID and matching acknowledgment without printing credentials. For existing ESP-IDF build directories, verify that the generated sdkconfig uses `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`. The previous internal-only setting caused a TLS allocation failure when both clients started.

On 2026-12-27 the PC tests passed and an ESP-IDF v5.5.6 build booted offline on a 16 MB ESP32-S3 with empty pairing data (recorded in the private upstream project log; not re-run in this public repository).

The new screens, the room, and the conversation have passed the PC tests and an ESP32-S3 build. On 2026-12-28 the updater flashed them to the BOX-3 on COM9 and kept its pairing. The boot log showed 501 recordings, 320 phrases, Wi-Fi, network time, acknowledged MQTT messages, 17.3 fps and 35 kB of free internal RAM. Touch, spoken commands and free talk have not been tried on the box yet.

On 2026-12-28 `tools/talk.py` sent four synthetic voice questions from the PC to the real Jetson. All four were transcribed correctly. From question to finished voice took 3.3 to 4.6 seconds, with hearing at about 1.1, the answer at 1.9 to 3.1 and the voice at about 0.5. In 23 typed requests Qwen chose the expected actions in 22. "I feel sleepy" also set the Sleep scene. Real voices, room noise and the box's microphone are untested. With Qwen and the speech service loaded, about 1.1 GB of the Jetson's memory stayed available. Its Wi-Fi also dropped once during the test. Known phrases and the room do not depend on it.

Still to test are physical display and touch, audio playback, spoken commands, buttons, microphone mute, free memory with both TLS clients, certificate validation, reconnection after outages and alert-free operation. PC tests cover the merged recordings, interaction rules, telemetry packet, control bounds and scheduler rollover.
