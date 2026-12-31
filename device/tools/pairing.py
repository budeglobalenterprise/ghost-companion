"""Office development board only. Prepare credentials locally without flashing the board."""

import ipaddress
import os
import re
import subprocess
import sys
from getpass import getpass
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import urlsplit


def api_url(value: str) -> str:
    """The rule of the firmware: https anywhere, plain http only to an address on the private network."""
    value = value.strip().rstrip("/")
    lan = re.fullmatch(r"http://([0-9.]+)(:[0-9]{1,5})?(/[a-zA-Z0-9._/-]*)?", value)
    if lan:
        try:
            private = any(ipaddress.ip_address(lan[1]) in ipaddress.ip_network(n)
                          for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))
        except ValueError:
            private = False
        if private:
            return value
    elif re.fullmatch(r"https://[a-zA-Z0-9][a-zA-Z0-9.-]*(:[0-9]{1,5})?(/[a-zA-Z0-9._/-]*)?", value):
        return value
    raise SystemExit("Use https, or http with the IP address of a machine on your own network.")


def conversation() -> dict[str, tuple[str, int, int]]:
    """Addresses, keys and names for the three OpenAI-compatible calls in talk.cpp."""
    fields = {
        "say_url": (api_url(input("Speech API, e.g. http://192.0.2.10:8100/v1 > ")), 1, 127),
        "chat_url": (api_url(input("Chat API, e.g. http://192.0.2.10:8080/v1 > ")), 1, 127),
    }
    for key, question in (("say_key", "Speech API key (blank for none) > "), ("chat_key", "Chat API key (blank for none) > ")):
        if value := getpass(question):
            fields[key] = (value, 1, 199)
    for key, question, usual, size in (("stt", "Speech to text model", "whisper-1", 47), ("llm", "Chat model", "qwen", 63),
                                       ("tts", "Text to speech model", "tts-1", 47), ("voice", "Voice", "alloy", 63)):
        fields[key] = (input(f"{question} [{usual}] > ").strip() or usual, 1, size)
    return fields


def main() -> None:
    if not os.environ.get("IDF_PATH"):
        raise SystemExit("Use the office ESP-IDF PowerShell.")
    generator = (
        Path(os.environ["IDF_PATH"])
        / "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py"
    )
    if not generator.is_file():
        raise SystemExit("ESP-IDF 5.5 NVS generator unavailable")
    if not sys.stdin.isatty():
        raise SystemExit("Use an interactive terminal with hidden input.")
    url = input("HTTPS API origin (blank for none) > ").strip().rstrip("/")
    parts = urlsplit(url)
    if url and (
        parts.scheme != "https"
        or not parts.hostname
        or parts.username is not None
        or parts.query
        or parts.fragment
        or parts.path
        or not url.isascii()
        or not re.fullmatch(r"https://[a-zA-Z0-9.-]+(:[0-9]{1,5})?", url)
    ):
        raise SystemExit("Use a trusted HTTPS origin")
    fields = {
        "ssid": (getpass("Wi-Fi SSID > "), 1, 31),
        "password": (getpass("Wi-Fi password > "), 8, 63),
    }
    if url:
        fields["token"] = (getpass("Ghost device key > "), 67, 67)
        fields["endpoint"] = (url + "/companions/sync", 1, 195)
        if not re.fullmatch(r"gc_[a-f0-9]{64}", fields["token"][0]):
            raise SystemExit("Invalid device key")
    if (
        input("Enable CircuitDigest Cloud MQTT telemetry and controls? [y/N] ").strip().lower()
        == "y"
    ):
        node = getpass("CircuitDigest MQTT node UUID > ").strip().lower()
        region = input("MQTT region [ap-in-1] > ").strip() or "ap-in-1"
        if not re.fullmatch(
            r"[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}", node
        ) or not re.fullmatch(r"[a-z0-9-]{1,24}", region):
            raise SystemExit("Invalid MQTT node or region")
        fields["cdc_id"] = (node, 36, 36)
        fields["cdc_region"] = (region, 1, 24)
        fields["cdc_key"] = (getpass("MQTT connection key (not account API key) > "), 1, 159)
    if input("Enable free talk through an OpenAI-compatible server? [y/N] ").strip().lower() == "y":
        fields |= conversation()
    if not url and "cdc_id" not in fields and "say_url" not in fields:
        raise SystemExit("No service selected. Leave the offline box unprovisioned.")
    offset = int(input("UTC offset in minutes (India is 330) > "))
    if not -720 <= offset <= 840:
        raise SystemExit("Invalid offset")
    rows = ["key,type,encoding,value", "ghost,namespace,,", f"offset,data,i32,{offset}"]
    for key, (value, lo, hi) in fields.items():
        if (
            not lo <= len(value.encode()) <= hi
            or not value.isprintable()
            or value != value.strip()
            or any(c in value for c in ',"')
        ):
            raise SystemExit(f"Unsupported {key}. Check length, commas, quotes and whitespace.")
        rows.append(f"{key},data,string,{value}")
    target = Path.home() / ".ghost-companion" / "pairing.bin"
    target.parent.mkdir(mode=0o700, exist_ok=True)
    if target.exists():
        raise SystemExit("A private image already exists. Move it to secure storage first.")
    with TemporaryDirectory() as folder:
        csv = Path(folder) / "data.csv"
        csv.write_text("\n".join(rows) + "\n", encoding="utf-8")
        subprocess.run(
            [sys.executable, str(generator), "generate", str(csv), str(target), "0x6000"],
            check=True,
        )
    target.chmod(0o600)
    print("Private development image created in ~/.ghost-companion. Never publish it.")


if __name__ == "__main__":
    main()
