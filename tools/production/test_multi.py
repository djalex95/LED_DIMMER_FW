"""Tests use release payloads from bundle.py build/multi. No hardware I/O."""
from pathlib import Path
import tempfile
import unittest
import json
from unittest.mock import patch

from labels import render, tspl
from production import profiles
from sensors import SensorLink, SensorPackage, SENSORS, OTP, META, slot
from station import BASE, program

ROOT = Path(__file__).resolve().parents[2]/"build/multi"


class Sim(SensorLink):
    def __init__(self, code):
        super().__init__("ABC123", code)
        self.mem = {BASE: b"\xff"*131072, OTP: b"\xff"*128,
                    0x40015800: b"\x67\x04\0\0", 0x1fff75e0: b"\x80\0\0\0",
                    0x1fff7590: bytes(range(12))}
        self.history = []

    def read(self, address, size):
        return self.mem[address][:size]

    def connect(self, *args):
        if args == ("-rst",):
            self.history.append("reset")
            return
        assert args[0] == "-d" and args[3] == "-v"
        addr = int(args[2], 16)
        data = Path(args[1]).read_bytes()
        if addr == OTP:
            assert self.mem[OTP] == b"\xff"*128 and len(data) == 8
        else:
            assert addr == BASE and len(data) == META+16
        self.mem[addr] = data + self.mem[addr][len(data):]
        self.history.append(addr)


class Tests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.log = Path(tmp.name)/"test.jsonl"

    def test_sensors(self):
        for code in SENSORS:
            link = Sim(code)
            pkg = SensorPackage.load(ROOT/"LevelSense", code)
            target = link.inspect()
            program(link, target, pkg, "A", self.log)
            self.assertEqual(link.mem[OTP][:8], slot(code))
            self.assertEqual(link.mem[BASE][0x1f000:], b"\xff"*4096)
            self.assertEqual(link.history, [BASE, OTP, "reset"])
            program(link, link.inspect(), pkg, "A", self.log)
            self.assertEqual(link.history.count(OTP), 1)
            rec = json.loads(self.log.read_text().splitlines()[-1])
            self.assertEqual(rec["board"], code)
            self.assertNotIn("pin", rec)

    def test_otp_conflict(self):
        link = Sim("1000")
        for data in [slot("1001"), slot("1000")*2, bytes(8)]:
            link.mem[OTP] = data.ljust(128, b"\xff")
            with self.assertRaises(ValueError):
                link.inspect()
        self.assertFalse(link.history)

    def test_reject_foreign_package_and_failed_verify(self):
        link = Sim("1000")
        target = link.inspect()
        with self.assertRaises(ValueError):
            program(link, target, SensorPackage.load(ROOT/"LevelSense", "1003"), "A", self.log)
        pkg = SensorPackage.load(ROOT/"LevelSense", "1000")
        with patch.object(link, "write"):
            with self.assertRaises(ValueError):
                program(link, target, pkg, "A", self.log)
        self.assertFalse(link.history)

    def test_labels(self):
        for profile in profiles(ROOT):
            plain = render(profile, "12345")
            private = render(profile, "12345", "000012")
            for label in (plain, private):
                self.assertEqual(label.size, (160, 80))
                self.assertEqual(label.crop((5, 29, 155, 30)).getextrema(), (0, 0))
            self.assertNotEqual(plain.tobytes(), private.tobytes())
            job = tspl(private, "2")
            self.assertEqual(len(private.tobytes()), 1600)
            self.assertIn(b"BITMAP 0,0,20,80,0," + private.tobytes(), job)
            self.assertTrue(job.endswith(b"PRINT 1,1\r\n"))
            with self.assertRaises(ValueError):
                tspl(plain, "1\r\nPRINT 2")
            for bad in ["12", "ABCDEF", "1234567"]:
                with self.assertRaises(ValueError):
                    render(profile, "12345", bad)

    def test_catalog(self):
        path = self.log.with_name("boards.json")
        data = profiles(ROOT)
        data[1]["driver"] = "dimmer061"
        path.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            profiles(path.parent)


if __name__ == "__main__":
    unittest.main()
