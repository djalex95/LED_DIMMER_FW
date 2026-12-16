"""Run after building rev061_factory. Never call CubeProgrammer."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock
import zipfile

import station as s

BUILD = Path(__file__).resolve().parents[2] / "build"
UID = bytes(range(12))
EMPTY = b"\xff" * s.SIZE


class Fake(s.SWD):
    def __init__(self):
        super().__init__("ABC123")
        self.flash = EMPTY
        self.uid = Mock(return_value=UID)
        self.connect = Mock()
        self.writes = 0

    def read(self, address, size):
        assert address == s.BASE
        return self.flash[:size]

    def write(self, data):
        self.writes += 1
        self.flash = data + self.flash[len(data):]


class Tests(unittest.TestCase):
    def setUp(self):
        self.src = next((BUILD / "rev061_factory/release").glob("*.ldprod"))
        self.p = s.Package.load(self.src)
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.log = Path(tmp.name) / "flash.jsonl"
        self.link = Fake()
        self.target = self.link.inspect()

    def run_program(self, rev=s.REV):
        s.program(self.link, self.target, self.p, rev, self.log)

    def history(self):
        return [json.loads(line)["status"] for line in self.log.read_text().splitlines()]

    def test_program_and_repeat(self):
        self.run_program()
        self.assertEqual(self.history(), ["START", "VERIFIZIERT"])
        self.link.connect.assert_called_once_with("-rst")
        self.target = self.link.inspect()
        self.assertFalse(self.target.blank)
        self.run_program()
        self.assertEqual(self.link.writes, 2)
        with self.assertRaises(ValueError):
            s.identify("ABC123", UID[::-1], self.link.flash)
        data = bytearray(self.link.flash)
        data[s.INFO+28] ^= 1
        with self.assertRaises(ValueError):
            s.identify("ABC123", UID, data)

    def test_unknown_flash(self):
        for offset in (0, s.INFO, s.SIZE-1):
            data = bytearray(EMPTY)
            data[offset] = 0
            with self.assertRaises(ValueError):
                s.identify("ABC123", UID, data)

    def test_revision_and_swap(self):
        with self.assertRaises(ValueError):
            self.run_program("0.5")
        self.link.uid.side_effect = [UID, UID[::-1]]
        with self.assertRaises(ValueError):
            self.run_program()
        self.assertEqual(self.link.writes, 0)
        self.assertEqual(self.history(), ["START", "FEHLER"])

    def test_failed_readback(self):
        self.link.write = Mock()
        with self.assertRaises(ValueError):
            self.run_program()
        self.link.connect.assert_not_called()
        self.assertEqual(self.history(), ["START", "FEHLER"])

    def test_silicon(self):
        for chip, swap, size in [(0x44e, 0, 512), (1, 0, 512), (0x44e, 1 << 31, 512), (0x44e, 0, 256)]:
            link = s.SWD("ABC123")
            link.read = Mock(side_effect=[x.to_bytes(4, "little") for x in (chip, swap)] +
                             [UID + size.to_bytes(4, "little")])
            if (chip, swap, size) == (0x44e, 0, 512):
                self.assertEqual(link.uid(), UID)
            else:
                with self.assertRaises(ValueError):
                    link.uid()

    def test_wrong_sha_and_bad_payload(self):
        dst = self.log.with_name(self.src.name)
        sums = dst.with_name("SHA256SUMS.txt")
        with zipfile.ZipFile(self.src) as src, zipfile.ZipFile(dst, "w") as out:
            out.writestr("boot.bin", src.read("boot.bin"))
            data = bytearray(src.read("app.ldimg"))
            data[-1] ^= 1
            out.writestr("app.ldimg", data)
        for sha, error in [(self.p.sha, "SHA256"), (s.digest(dst.read_bytes()), "CRC")]:
            sums.write_text(f"{sha}  {dst.name}\n")
            with self.assertRaisesRegex(ValueError, error):
                s.Package.load(dst)


if __name__ == "__main__":
    unittest.main()
