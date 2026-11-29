#!/usr/bin/env python3
"""Safe paired firmware + assets flasher for UV-K5/K1 multiboot slots (0x072x + 0x075x).

Hard guards (cannot be bypassed):
  1. Slot 0 (main system) is ALWAYS refused.
  2. Currently running slot (from 0x0750) is ALWAYS refused.
  3. Image size must be <= 120,832 B (MB_INT_APP_SIZE = 0x1D800).
  4. Image and assets must be flashed as a verified pair (0x0726 CRC32 + 0x0756 validate).
  5. Pre/post snapshot checks that all other slots' headers are byte-for-byte untouched.
"""
import argparse, hashlib, os, struct, sys, time, zlib
import serial

OBF = bytes([0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
             0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80])
MB_INT_APP_SIZE = 0x1D800   # 120,832 B
MB_SLOT_IMG_OFFSET = 0x1000
MB_SLOT_MAGIC = 0x31424D46  # "FMB1"
CHUNK = 128
ASSET_HDR = 32

def crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc

def obf(data: bytes) -> bytes:
    return bytes(b ^ OBF[i % 16] for i, b in enumerate(data))

def pack_frame(cmd_id: int, payload: bytes = b"") -> bytes:
    body = struct.pack("<HH", cmd_id, len(payload)) + payload
    if len(body) % 2:
        body += b"\x00"
    n = len(body)
    c = crc16(body)
    foot = bytes([(c & 0xFF) ^ OBF[n % 16], (c >> 8) ^ OBF[(n + 1) % 16]]) + b"\xDC\xBA"
    return b"\xAB\xCD" + struct.pack("<H", n) + obf(body) + foot

class Link:
    def __init__(self, port: str, baud: int = 38400):
        self.ser = serial.Serial(port, baud, timeout=0.05)
        self.buf = bytearray()

    def close(self):
        self.ser.close()

    def send(self, cmd_id: int, payload: bytes = b"", expect_id: int | None = None, timeout: float = 5.0) -> bytes:
        want = (cmd_id + 1) if expect_id is None else expect_id
        self.ser.reset_input_buffer()
        self.buf.clear()
        self.ser.write(pack_frame(cmd_id, payload))
        self.ser.flush()
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.ser.read(512)
            if chunk:
                self.buf += chunk
            start = self.buf.find(b"\xAB\xCD")
            if start > 0:
                del self.buf[:start]
                start = 0
            if start == 0 and len(self.buf) >= 8:
                n = struct.unpack_from("<H", self.buf, 2)[0]
                total = n + 8
                if n <= 1200 and len(self.buf) >= total:
                    if self.buf[total - 2:total] == b"\xDC\xBA":
                        body = obf(bytes(self.buf[4:4 + n]))
                        del self.buf[:total]
                        if n >= 4:
                            rid, rlen = struct.unpack_from("<HH", body, 0)
                            if rid == want:
                                return body[4:4 + rlen]
                    else:
                        del self.buf[:2]
        raise TimeoutError(f"timeout waiting reply 0x{want:04X} for cmd 0x{cmd_id:04X}")

def snap_slots(link: Link) -> dict[int, tuple[int, bytes]]:
    out = {}
    for s in range(4):
        r = link.send(0x0720, struct.pack("<B", s))
        out[s] = (r[1], r[2:66])
    return out

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--slot", type=int, required=True)
    ap.add_argument("--image", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--name", default="Doppler7.0")
    ap.add_argument("--version", default="v7.0.0")
    a = ap.parse_args()

    if a.slot == 0 or a.slot not in (1, 2, 3, 4):
        sys.exit(f"SLOT_PROTECTED: slot {a.slot} is forbidden (slot 0 is main system)")

    img = open(a.image, "rb").read()
    ast = open(a.assets, "rb").read()
    if len(img) == 0 or len(img) > MB_INT_APP_SIZE:
        sys.exit(f"IMAGE_SIZE_ERROR: {len(img)} B > {MB_INT_APP_SIZE} B")
    if len(ast) < ASSET_HDR + 1 or ast[:4] != b"FWA1":
        sys.exit(f"BAD_ASSETS_PACK: magic={ast[:4]!r} len={len(ast)}")
    img_crc = zlib.crc32(img) & 0xFFFFFFFF
    ast_hdr, ast_payload = ast[:ASSET_HDR], ast[ASSET_HDR:]
    print(f"image: {len(img)} B crc32=0x{img_crc:08X} sha256={hashlib.sha256(img).hexdigest()[:16]}")
    print(f"assets: {len(ast)} B payload={len(ast_payload)} B build_id={ast_hdr[16:24].hex()}")

    link = Link(a.port)
    try:
        ts = int(time.time()) & 0xFFFFFFFF
        hs = link.send(0x0514, struct.pack("<I", ts))
        fw_str = hs[:16].split(b"\x00")[0].decode("ascii", errors="ignore")
        ai = link.send(0x0750, struct.pack("<B", 0xFF))
        running_slot = ai[2]
        print(f"radio fw={fw_str!r} running_slot={running_slot} ts=0x{ts:08X}")
        if a.slot == running_slot:
            sys.exit(f"SLOT_IN_USE: target slot {a.slot} == running slot {running_slot}")

        before = snap_slots(link)

        # 1. Erase slot image region (128 KiB)
        r = link.send(0x0722, struct.pack("<BBI", a.slot, 0, ts), timeout=10.0)
        if r[1] != 0:
            sys.exit(f"slot erase failed: status={r[1]} raw={r.hex()}")
        print(f"slot {a.slot} erased OK")

        # 2. Write image at offset 0x1000 in 128 B chunks
        for off in range(0, len(img), CHUNK):
            piece = img[off:off + CHUNK]
            payload = struct.pack("<BBIHI", a.slot, 0, MB_SLOT_IMG_OFFSET + off, len(piece), ts) + piece
            rw = link.send(0x0724, payload)
            if rw[1] != 0:
                sys.exit(f"slot write failed at 0x{off:X}: status={rw[1]} raw={rw.hex()}")
            if (off // CHUNK) % 128 == 0:
                print(f"  image {off + len(piece)}/{len(img)} B", flush=True)

        # 3. Write 64-byte committed slot header at offset 0
        name_b = a.name.encode("ascii", "ignore")[:15].ljust(16, b"\x00")
        ver_b = a.version.encode("ascii", "ignore")[:15].ljust(16, b"\x00")
        slot_hdr = struct.pack("<IHHII16s16s16s",
                               MB_SLOT_MAGIC, 1, 1, len(img), img_crc,
                               name_b, ver_b, b"\x00" * 16)
        assert len(slot_hdr) == 64
        rw = link.send(0x0724, struct.pack("<BBIHI", a.slot, 0, 0, len(slot_hdr), ts) + slot_hdr)
        if rw[1] != 0:
            sys.exit(f"slot header write failed: status={rw[1]} raw={rw.hex()}")

        # 4. Validate slot image CRC32 (0x0726)
        rv = link.send(0x0726, struct.pack("<B", a.slot), timeout=10.0)
        got_crc, v_slot, v_st = struct.unpack_from("<IBB", rv, 0)
        print(f"slot {v_slot} validate: status={v_st} crc=0x{got_crc:08X} (expect 0x{img_crc:08X})")
        if v_st != 0 or got_crc != img_crc:
            sys.exit("SLOT_VALIDATE_FAILED")

        # 5. Erase + Write + Validate paired 16 KiB asset zone (0x0752/0x0754/0x0756)
        ra = link.send(0x0752, struct.pack("<BBI", a.slot, 0, ts), timeout=8.0)
        if ra[1] != 0:
            sys.exit(f"asset erase failed: status={ra[1]} raw={ra.hex()}")
        for off in range(0, len(ast_payload), CHUNK):
            piece = ast_payload[off:off + CHUNK]
            rwa = link.send(0x0754, struct.pack("<BBIHI", a.slot, 0, ASSET_HDR + off, len(piece), ts) + piece)
            if rwa[1] != 0:
                sys.exit(f"asset write failed at {off}: status={rwa[1]}")
        rwa = link.send(0x0754, struct.pack("<BBIHI", a.slot, 0, 0, len(ast_hdr), ts) + ast_hdr)
        if rwa[1] != 0:
            sys.exit(f"asset header write failed: status={rwa[1]}")
        rav = link.send(0x0756, struct.pack("<B", a.slot), timeout=5.0)
        print(f"assets slot {a.slot} validate: status={rav[1]}")
        if rav[1] != 0:
            sys.exit("ASSET_VALIDATE_FAILED")

        # 6. Verify all other slots byte-for-byte untouched
        after = snap_slots(link)
        for s in range(4):
            if s != a.slot and after[s] != before[s]:
                sys.exit(f"CRITICAL: slot {s} header changed unexpectedly!")
        st_t, hdr_t = after[a.slot]
        t_sz, t_crc = struct.unpack_from("<II", hdr_t, 8)
        t_nm = hdr_t[16:32].split(b"\x00")[0].decode("ascii", errors="ignore")
        print(f"VERIFIED slot {a.slot}: status={st_t} size={t_sz} crc=0x{t_crc:08X} name={t_nm!r}; slots 0..3 intact")
        return 0
    finally:
        link.close()

if __name__ == "__main__":
    sys.exit(main())
