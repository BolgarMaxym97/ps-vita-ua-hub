"""Zip files for vpk_test: a good homebrew VPK and the ones the Hub must refuse. Usage: make_vpk_fixtures.py OUT_DIR"""
import struct
import sys
import zipfile
from pathlib import Path


def sfo(entries):
    """A param.sfo with utf-8 string values."""
    keys, data, index = b"", b"", b""
    for key, value in entries.items():
        raw = value.encode() + b"\0"
        size = (len(raw) + 3) & ~3
        index += struct.pack("<HHIII", len(keys), 0x0204, len(raw), size, len(data))
        keys += key.encode() + b"\0"
        data += raw.ljust(size, b"\0")
    keys = keys.ljust((len(keys) + 3) & ~3, b"\0")
    key_off = 20 + len(index)
    return b"\0PSF" + struct.pack("<IIII", 0x101, key_off, key_off + len(keys), len(entries)) + index + keys + data


def vpk(path, files):
    with zipfile.ZipFile(path, "w") as z:
        for name, (data, method) in files.items():
            if name.endswith("/"):
                z.writestr(zipfile.ZipInfo(name), b"")
            else:
                z.writestr(name, data, compress_type=method)


out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
S, D = zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED
big = bytes(range(256)) * 4096  # 1 MB, several inflate chunks
good = {
    "eboot.bin": (b"SCE\0" + b"x" * 100, S),
    "sce_sys/": (b"", S),
    "sce_sys/param.sfo": (sfo({"TITLE_ID": "VITA00042", "CONTENT_ID": "UP0001-VITA00042_00-0000000000000042"}), D),
    "data/big.bin": (big, D),
}
vpk(out / "good.vpk", good)
vpk(out / "no_cid.vpk", {**good, "sce_sys/param.sfo": (sfo({"TITLE_ID": "VITA00042"}), D)})
vpk(out / "retail.vpk", {**good, "sce_sys/param.sfo": (sfo({"TITLE_ID": "PCSB00001"}), D)})
vpk(out / "hub.vpk", {**good, "sce_sys/param.sfo": (sfo({"TITLE_ID": "UAHB00001"}), D)})
vpk(out / "no_eboot.vpk", {k: v for k, v in good.items() if k != "eboot.bin"})
vpk(out / "evil.vpk", {**good, "../evil.txt": (b"x", S)})
vpk(out / "abs.vpk", {**good, "ux0:/evil.txt": (b"x", S)})
# a byte of the stored eboot.bin flipped: its CRC no longer matches
raw = bytearray((out / "good.vpk").read_bytes())
at = raw.index(b"SCE\0")
raw[at + 10] ^= 0xFF
(out / "bad_crc.vpk").write_bytes(bytes(raw))
(out / "not_zip.vpk").write_bytes(b"hello, this is not a zip file at all")
(out / "big.bin").write_bytes(big)
