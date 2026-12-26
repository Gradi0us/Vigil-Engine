"""Ảnh PE32+ tối thiểu để thử cách chọn điểm vào CLR."""
from pathlib import Path
from struct import pack_into
import sys

image = bytearray(1024)
image[:2] = b"MZ"
pack_into("<I", image, 60, 128)
pack_into("<IHH12xHH", image, 128, 0x4550, 0x8664, 1, 240, 0x22)
opt = 152
pack_into("<H", image, opt, 0x20b)
pack_into("<QII", image, opt + 24, 0x140000000, 4096, 512)
pack_into("<II", image, opt + 56, 8192, 512)
pack_into("<H", image, opt + 68, 3)
pack_into("<I", image, opt + 108, 16)
pack_into("<II", image, opt + 112 + 14 * 8, 4096, 72)
pack_into("<8sIIII12xI", image, opt + 240, b".text", 512, 4096, 512, 512, 0x60000020)
pack_into("<IHHIIII", image, 512, 72, 2, 5, 4168, 16, 1, 0x06000001)
image[584:588] = b"BSJB"
Path(sys.argv[1]).write_bytes(image)
