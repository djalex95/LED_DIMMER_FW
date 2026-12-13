"""End-to-end test: ble_update.py against sim_device --ble (real boot_proto.c, boot_ble.c, can_bridge_update()).
Usage: python test_ble_update.py <path to sim_device executable>"""
import contextlib
import importlib.util
import io
import pathlib
import struct
import sys
import tempfile
import unittest

TOOLS = pathlib.Path(__file__).parents[1] / "tools"
sys.path.insert(0, str(TOOLS))


def load(name):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


bu = load("ble_update")
pk = load("package_image")
SIM = None


def image(version, size=5000, fill=0x3C):
    data = bytearray([fill]) * size
    struct.pack_into("<II", data, 0, 0x20010000, pk.BASE + 65)
    return pk.package(data, version) + bytes(data)


class EndToEnd(unittest.TestCase):
    def run_tool(self, *args, sim_args=()):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = bu.main(["--pipe", " ".join([SIM, "--ble", *sim_args]), *args])
        return code, out.getvalue()

    def write(self, data):
        f = tempfile.NamedTemporaryFile(suffix=".ldimg", delete=False)
        f.write(data)
        f.close()
        return f.name

    def test_info_app(self):
        code, out = self.run_tool("info", sim_args=["--image"])
        self.assertEqual(code, 0, out)
        self.assertIn("SN 3FA9C21B, mode APP", out)
        self.assertIn("application 0.1.0", out)

    def test_flash_from_app(self):
        code, out = self.run_tool("flash", self.write(image(0x00020300)), sim_args=["--image"])
        self.assertEqual(code, 0, out)
        self.assertIn("switching to bootloader", out)
        self.assertIn("Done: application 2.3.0 running", out)

    def test_flash_empty_device(self):
        code, out = self.run_tool("flash", self.write(image(0x00010000, size=3001)))
        self.assertEqual(code, 0, out)
        self.assertIn("Done: application 1.0.0 running", out)

    def test_reject_damaged_file(self):
        data = bytearray(image(1))
        data[-1] ^= 1
        code, out = self.run_tool("flash", self.write(bytes(data)), sim_args=["--image"])
        self.assertEqual(code, 1)
        self.assertIn("CRC does not match", out)

    def test_enter_and_abort(self):
        code, out = self.run_tool("enter", sim_args=["--image"])
        self.assertEqual(code, 0, out)
        self.assertIn("BOOT_STANDBY", out)
        code, out = self.run_tool("abort")
        self.assertEqual(code, 0, out)
        self.assertIn("ABORT: OK", out)


if __name__ == "__main__":
    SIM = sys.argv.pop(1)
    unittest.main()
