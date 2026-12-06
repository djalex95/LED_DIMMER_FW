"""Unit tests for bootloader/tools/package_image.py (header layout, vector and length checks)."""
import importlib.util, pathlib, struct, unittest, zlib
spec=importlib.util.spec_from_file_location("package_image", pathlib.Path(__file__).parents[1]/"tools/package_image.py")
p=importlib.util.module_from_spec(spec);spec.loader.exec_module(p)
class PackageTests(unittest.TestCase):
    def image(self):
        data=bytearray(257);struct.pack_into("<II",data,0,0x20010000,p.BASE+65);return data
    def test_header(self):
        data=self.image();h=p.package(data,0x200)
        self.assertEqual(len(h),48);self.assertEqual(struct.unpack_from("<I",h,24)[0],len(data))
        self.assertEqual(struct.unpack_from("<I",h,28)[0],zlib.crc32(data))
        self.assertEqual(struct.unpack_from("<I",h,32)[0],zlib.crc32(h[:32]))
        self.assertEqual(h[36:],bytes(12));self.assertEqual(len(p.COMMIT),16)
    def test_reject_vectors(self):
        for sp,pc in [(0x20000000,p.BASE+65),(0x20020008,p.BASE+65),(0x20000001,p.BASE+65),(0x20010000,p.BASE+64),(0x20010000,0x08000041),(0x20010000,p.BASE+259)]:
            data=self.image();struct.pack_into("<II",data,0,sp,pc)
            with self.assertRaises(ValueError):p.package(data,1)
    def test_lengths(self):
        for data in [b"",bytes(7),bytes(p.CAPACITY+1)]:
            with self.assertRaises(ValueError):p.package(data,1)
if __name__=="__main__":unittest.main()
