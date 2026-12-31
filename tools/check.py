"""Run local Ghost Companion device checks without provisioning, USB access or live services."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
DEVICE = ROOT / "device"


def checks():
    yield "updater", DEVICE, [sys.executable, "-m", "unittest", "discover", "-s", "test", "-p", "test_update.py"]
    yield "firmware-host", DEVICE, ["cmd.exe", "/d", "/c", r"tools\test-device.cmd"]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="Print only the machine-readable summary")
    args = parser.parse_args()
    env = {k: v for k, v in os.environ.items() if not k.startswith("TEST_SUPABASE_")}
    env.update(OPENAI_API_KEY="", SPEECH_API_KEY="", CHAT_API_KEY="", TEST_SUPABASE_URL="")
    results = []
    for name, cwd, command in checks():
        row = {"check": name, "status": "failed"}
        try:
            run = subprocess.run(command, cwd=cwd, env=env, stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True, errors="replace", timeout=300)
            row["exit"] = run.returncode
            if not args.json:
                print(run.stdout.rstrip(), flush=True)
            if run.returncode == 0:
                row["status"] = "passed"
                if name == "updater":
                    count = re.search(r"Ran (\d+) tests?", run.stdout)
                    if not count or int(count[1]) == 0:
                        row["status"] = "no-tests"
                    else:
                        row["tests"] = int(count[1])
                if name == "firmware-host":
                    counts = re.search(r"ok: (\d+) lines, (\d+) phrases", run.stdout)
                    if counts:
                        row.update(clips=int(counts[1]), phrases=int(counts[2]))
                    elif "SKIPPED: voice-pack tests" in run.stdout:
                        row["voice_tests"] = "skipped"
                    else:
                        row["status"] = "missing-result"
        except (OSError, subprocess.TimeoutExpired) as exc:
            row["error"] = type(exc).__name__
            if not args.json:
                print(f"{name} failed. {exc}", file=sys.stderr)
        results.append(row)
    ok = all(row["status"] == "passed" for row in results)
    print(json.dumps({"ok": ok, "scope": "host only (device)", "results": results}, indent=2))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
