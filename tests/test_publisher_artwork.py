import hashlib
import struct
import unittest
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]/"Brand/publisher"
class PublisherArtwork(unittest.TestCase):
    def test_exact_web_favicon(self):
        svg=(ROOT/"favicon.svg").read_bytes()
        self.assertEqual(hashlib.sha1(b"blob "+str(len(svg)).encode()+b"\0"+svg).hexdigest(),
                         "9ad48669f024f35824a7bf9946c6b82069965ff2")
    def test_windows_icon_frames(self):
        icon=(ROOT/"noqeri.ico").read_bytes()
        reserved,kind,n=struct.unpack_from("<HHH",icon)
        self.assertEqual((reserved,kind,n),(0,1,7))
        dimensions=[]
        for i in range(n):
            width,height,_,_,planes,bits,size,offset=struct.unpack_from("<BBBBHHII",icon,6+16*i)
            w,h=width or 256,height or 256
            dimensions.append(w)
            self.assertEqual(w,h)
            self.assertEqual((planes,bits),(1,32))
            self.assertLessEqual(offset+size,len(icon))
            self.assertEqual(struct.unpack_from("<IiiHH",icon,offset),(40,w,2*h,1,32))
        self.assertEqual(dimensions,[16,24,32,48,64,128,256])
    def test_header_bitmap(self):
        header=(ROOT/"installer-header.bmp").read_bytes()
        self.assertEqual(header[:2],b"BM")
        self.assertEqual(struct.unpack_from("<ii",header,18),(150,57))

if __name__=="__main__":
    unittest.main()
