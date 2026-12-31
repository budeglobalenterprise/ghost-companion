"""Build and safely update an existing Ghost Companion from Windows."""

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
import time
from contextlib import ExitStack
from datetime import datetime
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / "firmware"
BUILD = FW / "build"
FLASH_SIZE = 0x1000000
PAIRING = 0xFFA000
LAYOUT = {
    "nvs": (0x9000, 0x6000), "phy_init": (0xF000, 0x1000),
    "factory": (0x10000, 0x400000), "model": (0x410000, 0x2B0000),
    "voice": (0x6C0000, 0x93A000), "pairing": (PAIRING, 0x6000),
}


def check(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def choose_port(ports: list[Any], requested: str | None) -> Any:
    candidates = [p for p in ports if (p.vid, p.pid) == (0x303A, 0x1001)
                  and (not requested or p.device.lower() == requested.lower())]
    check(len(candidates) == 1, "Connect one USB Serial/JTAG box or specify --port COMx.")
    return candidates[0]


def validate_table(data: bytes) -> None:
    check(len(data) == 3072, "Invalid partition table size.")
    records = {}
    for pos in range(0, len(data) - 31, 32):
        magic, _, _, start, size, label, _ = struct.unpack_from("<HBBII16sI", data, pos)
        if magic != 0x50AA:
            break
        records[label.rstrip(b"\0").decode("ascii")] = (start, size)
    check(records == LAYOUT and len(records) * 32 == pos, "Unexpected partition table.")


def images() -> dict[int, Path]:
    cfg = json.loads((BUILD / "flasher_args.json").read_text())
    check(cfg["extra_esptool_args"]["chip"] == "esp32s3" and
          cfg["flash_settings"]["flash_size"] == "16MB", "Expected a 16 MB ESP32-S3.")
    paths = {int(a, 16): BUILD / f for a, f in cfg["flash_files"].items()}
    required = {0: 0x8000, 0x8000: 0x1000, **dict(LAYOUT[k] for k in ("factory", "model"))}
    limits = {**required, 0x6C0000: LAYOUT["voice"][1]}
    check(required.keys() <= paths.keys() <= limits.keys(),
          "Unexpected flash targets. No settings or pairing writes allowed.")
    if 0x6C0000 not in paths:
        print("No voice image in build. Existing voice partition will not be touched or erased.")
    for addr, path in paths.items():
        size = path.stat().st_size
        check(0 < size <= limits[addr], f"Invalid image size for {path.name}.")
        print(f"{path.name}: {size:,} bytes")
    validate_table(paths[0x8000].read_bytes())
    check(is_companion(paths[0x10000].read_bytes()), "Wrong application image.")
    return paths


def is_companion(data: bytes) -> bool:
    # ESP-IDF app description begins immediately after the image and first segment headers.
    return data[:1] == b"\xe9" and data[80:112].split(b"\0")[0] == b"ghost_companion"


def digest(data: bytes) -> str:
    # Match the ESP ROM flash checksum, including esptool's word padding.
    return hashlib.md5(data + b"\xff" * (-len(data) % 4)).hexdigest()


def changed(esp: Any, paths: dict[int, Path]) -> dict[int, Path]:
    pending = {}
    for addr, path in paths.items():
        data = path.read_bytes()
        if esp.flash_md5sum(addr, (len(data) + 3) & ~3).lower() != digest(data):
            pending[addr] = path
    return pending


def backup(esp: Any, mac: str) -> None:
    folder = Path.home() / ".ghost-companion" / "backups"
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    dest = folder / f"{mac}-{datetime.now():%Y%m%d-%H%M%S}.bin"
    temp = dest.with_suffix(".partial")
    # A previous snapshot can supply unchanged blocks, including the large voice pack.
    previous = max((p for p in folder.glob(f"{mac}-*.bin")
                    if not p.is_symlink() and p.stat().st_size == FLASH_SIZE),
                   key=lambda p: p.stat().st_mtime_ns, default=None)
    prior = previous.read_bytes() if previous else b""
    print("Backing up all 16 MB before writing. Keep USB connected.")
    with temp.open("xb") as out:
        temp.chmod(0o600)
        block = 0x40000
        for start in range(0, FLASH_SIZE, block):
            data = prior[start:start + block]
            if not data or digest(data) != esp.flash_md5sum(start, block).lower():
                data = esp.read_flash(start, block)
            out.write(data)
            if (start + block) % 0x100000 == 0:
                print(f"Backup {(start + block) // 0x100000}/16 MB")
        out.flush()
        os.fsync(out.fileno())
    data = temp.read_bytes()
    check(len(data) == FLASH_SIZE and digest(data) == esp.flash_md5sum(0, FLASH_SIZE).lower(),
          "Backup verification failed. No flash writes made.")
    temp.rename(dest)
    print(f"Verified private backup: {dest}")


def write(esp: Any, pending: dict[int, Path]) -> None:
    from esptool.cmds import write_flash

    with ExitStack() as stack:
        files = [(addr, stack.enter_context(path.open("rb"))) for addr, path in sorted(pending.items())]
        # Use the same already-identified connection for backup, write and readback.
        write_flash(esp, argparse.Namespace(
            chip="esp32s3", flash_mode="keep", flash_size="keep", flash_freq="keep",
            addr_filename=files, compress=True, no_stub=False, no_compress=False,
            force=False, encrypt=False, encrypt_files=None, erase_all=False,
            no_progress=True, verify=False,
        ))


def boot(port: Any, clock_only: bool = False) -> None:
    port.timeout = 0.25
    port.write_timeout = 1
    start = retry = time.monotonic()
    markers = {"ghost: daily routine", "ghost: clock ready"}
    if not clock_only:
        markers.update({"lines,", "Successfully load srmodels", "pictures a second", "ears:"})
    # Only report known diagnostic markers. Never save raw audio, Wi-Fi or profile logs.
    while time.monotonic() - start < 66:
        now = time.monotonic()
        if now >= retry and "ghost: daily routine" not in markers and "ghost: clock ready" in markers:
            local = int(time.time() + datetime.now().astimezone().utcoffset().total_seconds())
            try:
                port.write(f"\nG21TIME {local}\n".encode("ascii"))
            except OSError:
                print("USB clock input unavailable. Waiting for network time.")
                retry = float("inf")
                continue
            retry = now + 1
        line = port.readline().decode(errors="replace")
        if "waiting for download" in line:
            raise RuntimeError("Board stayed in download mode. Release BOOT and reset the box.")
        if any(tag in line for tag in ("cloud: MQTT connected", "cloud: MQTT publish acknowledged",
                                       "cloud: Telemetry queued", "cloud: Service confirmed",
                                       "cloud: Service rejected", "cloud: Telemetry queue failed")):
            print(line.strip())
        if any(item in line for item in ("ghost: internal RAM", "ghost: Wi-Fi", "ghost: Skipping Wi-Fi",
                                         "ghost: clock ready (network)", "ghost: reset reason")):
            print(line.strip())
        check(not any(s in line for s in ("Guru Meditation", "abort()", "Backtrace:", "Rebooting...",
                                          "No voices on the box", "Settings unavailable")),
              "Boot error. Check the board's serial console.")
        for marker in tuple(markers):
            if marker in line:
                print(line.strip())
                markers.remove(marker)
        if not markers and (clock_only or time.monotonic() - start >= 45):
            print("Clock synchronized." if clock_only else "Verified Ghost Companion boot.")
            return
    raise RuntimeError("Boot checks missing: " + ", ".join(sorted(markers)))


def watch_clock(serial_number: str) -> None:
    """Only reconnect to the same USB device after it disappears and returns."""
    import serial
    from serial.tools.list_ports import comports

    print("Leave this window open for offline clock sync on USB reconnect. Close anytime.")
    connected = True
    while True:
        time.sleep(0.5)
        matches = [p for p in comports() if (p.vid, p.pid, p.serial_number) ==
                   (0x303A, 0x1001, serial_number)]
        if not matches:
            connected = False
        elif not connected and len(matches) == 1:
            connected = True
            try:
                with serial.Serial(port=None, baudrate=115200, write_timeout=2) as com:
                    com.dtr = com.rts = False
                    com.port = matches[0].device
                    com.open()
                    boot(com, clock_only=True)
            except (OSError, RuntimeError) as exc:
                print(f"Clock sync unavailable: {exc}")


def deploy(paths: dict[int, Path], requested: str | None) -> str:
    import esptool
    from serial.tools.list_ports import comports

    check(esptool.__version__.startswith("4."), "Use the ESP-IDF 5.5 esptool 4 environment.")
    port = choose_port(list(comports()), requested)
    print(f"Checking {port.device}...")
    esp = esptool.detect_chip(port.device)
    try:
        try:
            check(esp.CHIP_NAME == "ESP32-S3" and not esp.secure_download_mode
                  and not esp.get_secure_boot_enabled() and not esp.get_flash_encryption_enabled(),
                  "Expected an unencrypted ESP32-S3 development board.")
            mac = bytes(esp.read_mac()).hex()
            check(mac == (port.serial_number or "").replace(":", "").lower(), "USB identity changed.")
            esp = esp.run_stub()
            esp.change_baud(921600)
            check(esp.flash_id() >> 16 == 0x18, "Expected 16 MB flash.")
            esp.flash_set_parameters(FLASH_SIZE)
            check(is_companion(esp.read_flash(0x10000, 4096)), "This is not a Ghost Companion installation.")
            pending = changed(esp, paths)
            check(0x8000 not in pending, "Board layout differs. Refusing to replace settings or pairing.")
            pairing = esp.flash_md5sum(PAIRING, FLASH_SIZE - PAIRING)
            if pending:
                print("Updating only:", ", ".join(p.name for p in pending.values()))
                before = {p: digest(p.read_bytes()) for p in pending.values()}
                backup(esp, mac)
                check(all(digest(p.read_bytes()) == expected for p, expected in before.items()),
                      "Build changed during backup. Run the updater again.")
                write(esp, pending)
                check(not changed(esp, pending), "Image verification failed.")
            else:
                print("Already up to date. No flash writes.")
            check(esp.flash_md5sum(PAIRING, FLASH_SIZE - PAIRING) == pairing, "Pairing mismatch.")
            print("Pairing unchanged.")
        finally:
            esp.hard_reset()
        boot(esp._port)
    finally:
        esp._port.close()
    return port.serial_number


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Run tests and build without accessing USB")
    parser.add_argument("--port", help="Select one box if several are connected")
    parser.add_argument("--watch-clock", action="store_true", help="Sync the same box on later USB reconnects")
    args = parser.parse_args()
    idf = Path(os.environ["IDF_PATH"]) / "tools/idf.py"
    subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "test", "-p", "test_update.py"],
                   cwd=ROOT, check=True)
    subprocess.run(["cmd.exe", "/d", "/c", r"tools\test-device.cmd"], cwd=ROOT, check=True)
    subprocess.run([sys.executable, str(idf), "build"], cwd=FW, check=True)
    paths = images()
    if not args.check:
        serial_number = deploy(paths, args.port)
        if args.watch_clock:
            try:
                watch_clock(serial_number)
            except KeyboardInterrupt:
                print("Clock watcher stopped.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        raise SystemExit(f"Update stopped: {error}") from None
