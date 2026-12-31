"""Send one recording through the three calls that the box makes, and print the time of each.

    python tools/talk.py question.wav --speech http://192.0.2.10:8100/v1 --chat http://192.0.2.10:8080/v1

Keys come from SPEECH_API_KEY and CHAT_API_KEY, or from config/device_secrets.json (speech.api_key, vlm.api_key).
The prompt and the schema are read from the firmware. The answer is saved as build/answer.wav.
"""

import argparse
import json
import os
import re
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATE = ("Time 10:24. Next reminder: Walk at 17:30. Focus today: 25 of 50 minutes, 1 drifts. Energy: okay. "
         "Room: light on, brightness 70, colour warm, fan speed 0, plug on.")


def constant(name: str) -> str:
    """A string constant of talk.h, in either way of writing it."""
    source = (ROOT / "firmware/main/talk.h").read_text(encoding="utf-8")
    body = source.split(f"constexpr const char *{name} =", 1)[1]
    parts = []
    for line in body.splitlines()[1:]:
        line = line.strip()
        done = line.endswith(";")
        line = line.rstrip(";")
        parts.append(raw[1] if (raw := re.fullmatch(r'R"\((.*)\)"', line)) else json.loads(line))
        if done:
            return "".join(parts)
    raise ValueError(name)


def key(env: str, section: str) -> str:
    if env in os.environ:
        return os.environ[env]
    path = ROOT.parent / "config/device_secrets.json"
    return json.loads(path.read_text(encoding="utf-8")).get(section, {}).get("api_key", "") if path.exists() else ""


def post(url: str, secret: str, kind: str, body: bytes) -> bytes:
    headers = {"Content-Type": kind} | ({"Authorization": f"Bearer {secret}"} if secret else {})
    try:
        with urllib.request.urlopen(urllib.request.Request(url, body, headers), timeout=60) as reply:
            return reply.read()
    except urllib.error.HTTPError as error:
        raise SystemExit(f"{url}: {error.code} {error.read()[:300].decode(errors='replace')}") from None
    except OSError as error:
        raise SystemExit(f"{url}: {error}") from None


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("wav", type=Path, nargs="?", help="16-bit WAV with one question")
    parser.add_argument("--text", help="Skip the hearing and ask this")
    parser.add_argument("--speech", required=True, help="OpenAI-compatible speech API base URL, e.g. http://192.0.2.10:8100/v1")
    parser.add_argument("--chat", required=True, help="OpenAI-compatible chat API base URL, e.g. http://192.0.2.10:8080/v1")
    parser.add_argument("--stt", default="whisper-1")
    parser.add_argument("--llm", default="qwen")
    parser.add_argument("--tts", default="tts-1")
    parser.add_argument("--voice", default="alloy")
    a = parser.parse_args()
    if bool(a.wav) == bool(a.text):
        parser.error("give a WAV or --text")
    speech_key, chat_key = key("SPEECH_API_KEY", "speech"), key("CHAT_API_KEY", "vlm")

    heard, start = a.text, time.perf_counter()
    if a.wav:
        mark = "ghost7d1f0c52"
        body = b""
        for name, value in (("model", a.stt), ("language", "en"), ("response_format", "json")):
            body += f'--{mark}\r\nContent-Disposition: form-data; name="{name}"\r\n\r\n{value}\r\n'.encode()
        body += (f'--{mark}\r\nContent-Disposition: form-data; name="file"; filename="said.wav"\r\n'
                 "Content-Type: audio/wav\r\n\r\n").encode() + a.wav.read_bytes() + f"\r\n--{mark}--\r\n".encode()
        heard = json.loads(post(a.speech + "/audio/transcriptions", speech_key,
                                f"multipart/form-data; boundary={mark}", body))["text"]
    hearing = time.perf_counter()
    print(f"heard   {hearing - start:5.2f} s  {heard}")

    lan = a.chat.startswith("http://")
    ask = {"model": a.llm, "response_format": json.loads(constant("SCHEMA")),
           "messages": [{"role": "system", "content": constant("PROMPT")},
                        {"role": "user", "content": f"[{STATE}]\n{heard}"}]}
    ask |= {"max_tokens": 220, "temperature": 0.2} if lan else {"max_completion_tokens": 2000}
    out = json.loads(post(a.chat + "/chat/completions", chat_key, "application/json", json.dumps(ask).encode()))
    answer = json.loads(out["choices"][0]["message"]["content"])
    thinking = time.perf_counter()
    print(f"answer  {thinking - hearing:5.2f} s  {json.dumps(answer)}")

    sound = post(a.speech + "/audio/speech", speech_key, "application/json", json.dumps(
        {"model": a.tts, "voice": a.voice, "input": answer["reply"], "response_format": "wav"}).encode())
    (ROOT / "build").mkdir(exist_ok=True)
    (ROOT / "build/answer.wav").write_bytes(sound)
    print(f"voice   {time.perf_counter() - thinking:5.2f} s  {len(sound)} bytes\ntotal   {time.perf_counter() - start:5.2f} s")


if __name__ == "__main__":
    main()
