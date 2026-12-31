"""Offline tests for the updater. No serial ports or credentials are used."""

import os
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from tools import update


class UpdateTest(unittest.TestCase):
    def test_port_selection(self) -> None:
        a, b = [SimpleNamespace(vid=0x303A, pid=0x1001, device=name) for name in ("COM3", "COM9")]
        other = SimpleNamespace(vid=None, pid=None, device="COM6")
        self.assertIs(update.choose_port([other, a], None), a)
        self.assertIs(update.choose_port([a, b], "com9"), b)
        for ports in ([], [a, b], [other]):
            with self.assertRaises(RuntimeError):
                update.choose_port(ports, None)

    def test_partition_guards(self) -> None:
        table = b"".join(struct.pack("<HBBII16sI", 0x50AA, 0, 0, addr, size, k.encode(), 0)
                         for k, (addr, size) in update.LAYOUT.items()).ljust(3072, b"\xff")
        update.validate_table(table)
        for bad in (table[:5], table.replace(b"pairing", b"unknown"), table[:4] + bytes(4) + table[8:]):
            with self.assertRaises(RuntimeError):
                update.validate_table(bad)
        self.assertFalse(update.is_companion(b"\xe9" + bytes(79) + b"some_other_app"))

    def test_skip_and_padding(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            image = Path(d) / "test.bin"
            image.write_bytes(b"abc")
            esp = Mock()
            esp.flash_md5sum.return_value = update.digest(b"abc\xff")
            paths = {0x410000: image}
            self.assertEqual(update.changed(esp, paths), {})
            esp.flash_md5sum.assert_called_once_with(0x410000, 4)
            image.write_bytes(b"def")
            self.assertEqual(update.changed(esp, paths), paths)

    def test_incomplete_backup(self) -> None:
        esp = Mock()
        esp.read_flash.return_value = b"short"
        with tempfile.TemporaryDirectory() as d, patch.object(Path, "home", return_value=Path(d)):
            with patch("builtins.print"), self.assertRaisesRegex(RuntimeError, "Backup verification failed"):
                update.backup(esp, "test")
            self.assertFalse(list(Path(d).rglob("*.bin")))

    def test_verified_backup_reuses_only_matching_blocks(self) -> None:
        esp = Mock()
        block = 0x40000
        original = bytes(block * 2)
        flash = bytes(block) + b"x" * block
        esp.flash_md5sum.side_effect = lambda addr, size: update.digest(flash[addr:addr + size])
        esp.read_flash.side_effect = lambda addr, size: flash[addr:addr + size]
        with tempfile.TemporaryDirectory() as d, patch.object(Path, "home", return_value=Path(d)):
            folder = Path(d) / ".ghost-companion" / "backups"
            folder.mkdir(parents=True)
            older = folder / "test-pre21.bin"
            older.write_bytes(b"z" * len(original))
            os.utime(older, (1000, 1000))
            (folder / "test-2026.bin").write_bytes(original)
            with patch.object(update, "FLASH_SIZE", len(flash)), patch("builtins.print"):
                update.backup(esp, "test")
            esp.read_flash.assert_called_once_with(block, block)
            self.assertEqual(next(folder.glob("test-2???????-*.bin")).read_bytes(), flash)

    def test_usb_clock_requires_ghost_boot(self) -> None:
        port = Mock()
        port.readline.side_effect = [b"other firmware\n", b"I (10) ghost: daily routine off\n",
                                     b"I (30) ghost: clock ready (USB)\n"]
        with patch("builtins.print"):
            update.boot(port, clock_only=True)
        self.assertEqual(port.write.call_count, 1)
        self.assertRegex(port.write.call_args.args[0], rb"^\nG21TIME \d{10}\n$")
        port.reset_mock()
        port.readline.side_effect = [b"Guru Meditation Error\n"]
        with self.assertRaises(RuntimeError):
            update.boot(port, clock_only=True)
        port.write.assert_not_called()

    def test_reconnect_only_same_device(self) -> None:
        box = SimpleNamespace(vid=0x303A, pid=0x1001, serial_number="mine", device="COM9")
        other = SimpleNamespace(vid=0x303A, pid=0x1001, serial_number="other", device="COM7")
        with patch("serial.tools.list_ports.comports", side_effect=[[box], [], [other], [box], KeyboardInterrupt]), \
             patch("serial.Serial") as serial, patch("tools.update.boot") as boot, \
             patch("time.sleep"), patch("builtins.print"), self.assertRaises(KeyboardInterrupt):
            update.watch_clock("mine")
        com = serial.return_value.__enter__.return_value
        self.assertEqual(com.port, "COM9")
        com.open.assert_called_once()
        boot.assert_called_once_with(com, clock_only=True)
