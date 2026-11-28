#!/usr/bin/env python3
"""Write the 16 KiB firmware-asset zone of one multiboot slot over serial.

The devloop tools only cover the slot image (0x0722/0x0724/0x0726). Fonts and menu
texts live in a separate 16 KiB zone per slot (0x0752/0x0754/0x0756), so an image
alone boots to a blank LCD (LCD_BLANK in doppler.h).

Wire format (firmware/App/app/uart.c:286-330 send, :944-1045 parse), all bodies are
obfuscated with the 16-byte table, CRC-16/poly 0x1021 over the PLAINTEXT body:
  AB CD | len u16 LE | body^OBF | crc16^OBF[n] crc16>>8^OBF[n+1] | DC BA
"""
import argparse, struct, sys, time

try:
    import serial
except ImportError:
    sys.exit("pyserial missing: python -m pip install pyserial")

MB_OK = 0
CHUNK = 128
ASSET_HDR = 32
STATUS = {0: "MB_OK", 1: "MB_ERR_MAGIC", 2: "MB_ERR_SIZE", 3: "MB_ERR_CRC",
          4: "MB_ERR_ARG", 8: "MB_ERR_AUTH", 16: "MB_ERR_MISMATCH"}
OBF = bytes([0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
             0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80])


def crc16(data):
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def obf(data):
    return bytes(b ^ OBF[i % 16] for i, b in enumerate(data))


def frame(cmd_id, payload=b""):
    body = struct.pack("<HH", cmd_id, len(payload)) + payload
    n = len(body)
    crc = crc16(body)
    foot = bytes([(crc & 0xFF) ^ OBF[n % 16], (crc >> 8) ^ OBF[(n + 1) % 16]]) + b"\xDC\xBA"
    return b"\xAB\xCD" + struct.pack("<H", n) + obf(body) + foot


class Link:
    def __init__(self, port, baud):
        self.ser = serial.Serial(port, baud, timeout=0.05)
        self.buf = bytearray()

    def send(self, cmd_id, payload=b""):
        self.ser.reset_input_buffer()
        self.buf.clear()
        self.ser.write(frame(cmd_id, payload))
        self.ser.flush()
        return self.reply(cmd_id + 1)

    def reply(self, want_id, timeout=5.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.ser.read(256)
            if chunk:
                self.buf += chunk
            start = self.buf.find(b"\xAB\xCD")
            if start >= 0 and start + 8 <= len(self.buf):
                n = struct.unpack_from("<H", self.buf, start + 2)[0]
                total = n + 8
                if n <= 200 and start + total <= len(self.buf):
                    enc = bytes(self.buf[start + 4:start + 4 + n])
                    body = obf(enc)
                    crc_rx = ((enc[n] ^ OBF[n % 16]) | ((enc[n + 1] ^ OBF[(n + 1) % 16]) << 8)) if len(enc) > n + 1 else None
                    if self.buf[start + 4 + n + 2:start + 8 + n] == b"\xDC\xBA":
                        del self.buf[:start + total]
                        if crc_rx is not None and crc16(body) != crc_rx:
                            continue
                        rid = struct.unpack_from("<H", body, 0)[0] if n >= 4 else 0
                        if rid == want_id:
                            return body[4:]
                        continue
        raise TimeoutError("no reply 0x%04X" % want_id)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=38400)
    ap.add_argument("--slot", type=int, required=True, choices=[0xFF, 1, 2, 3, 4],
                    help="0xFF = the running slot (firmware resolves it)")
    ap.add_argument("--bin", required=True)
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()

    blob = open(a.bin, "rb").read()
    if len(blob) < ASSET_HDR + 1 or blob[:4] != b"FWA1":
        sys.exit("bad asset pack %r" % blob[:4])
    hdr, payload = blob[:ASSET_HDR], blob[ASSET_HDR:]
    print("assets %d B (payload %d) slot=%d" % (len(blob), len(payload), a.slot))
    if a.dry:
        return 0

    link = Link(a.port, a.baud)
    ts = int(time.time()) & 0xFFFFFFFF
    info = link.send(0x0514, struct.pack("<I", ts))
    print("handshake fw=%s ts=0x%08X" % (info[:16].split(b"\x00")[0].decode(errors="replace"), ts))

    st = link.send(0x0752, struct.pack("<BBHI", a.slot, 0, 0, ts))[1]
    print("erase zone %d -> %s(%d)" % (a.slot, STATUS.get(st, "?"), st))
    if st != MB_OK:
        sys.exit("erase failed")

    def write(off, data):
        body = link.send(0x0754, struct.pack("<BBHI", a.slot, 0, off, len(data)) + struct.pack("<I", ts) + data)
        if body[1] != MB_OK:
            sys.exit("write off=%d -> %s" % (off, STATUS.get(body[1], body[1])))

    done = 0
    for off in range(0, len(payload), CHUNK):
        piece = payload[off:off + CHUNK]
        write(ASSET_HDR + off, piece)
        done += len(piece)
        if (off // CHUNK) % 16 == 0:
            print("  %d/%d B" % (done, len(payload)), flush=True)
    write(0, hdr)
    print("payload %d B + header %d B written" % (done, len(hdr)))

    st = link.send(0x0756, struct.pack("<B", a.slot))[1]
    print("validate zone %d -> %s(%d)" % (a.slot, STATUS.get(st, "?"), st))
    return 0 if st == MB_OK else 1


if __name__ == "__main__":
    sys.exit(main())
