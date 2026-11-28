
import sys, struct
sys.path.insert(0, "pctool/app")
import doppler_core as core
from datetime import datetime, timedelta, timezone

p = core.Pass()
p.aos = datetime(2026, 11, 28, 12, 0, 0, tzinfo=timezone.utc)
p.los = p.aos + timedelta(seconds=20)
p.max_el = 30
p.samples = [(0, -1200, 5, 1800, 40, 10),
             (10, 0, 30, 900, 0, 20),
             (20, 1200, 5, 1800, -40, 30)]
blob = core.build_table([p], 43780000, 10.0, tz_hours=8)
pad = core.DPH_SAMPLE_OFF - (16 + core.DPH_ENTRY)     # 条目区补 0 到 0x1000
want = (16 + core.DPH_ENTRY) + pad + 3 * 8        # = SAMPLE_OFF + 3×8 = 4120
assert len(blob) == want == core.DPH_SAMPLE_OFF + 3 * core.DPH_PT, (len(blob), want)
magic, ver, count, hdr, doff, _ = struct.unpack_from("<4sBBHII", blob, 0)
assert (magic, ver, count, hdr) == (b"DPT1", 6, 1, 16), (magic, ver, count, hdr)
assert doff == core.DPH_BASE + core.DPH_SAMPLE_OFF, hex(doff)
body = blob[core.DPH_SAMPLE_OFF:]
row = [struct.unpack_from("<hBHbH", body, i * 8) for i in range(3)]
azs = [r[4] for r in row]
assert azs == [10, 20, 30], azs
assert [r[0] for r in row] == [-1200, 0, 1200]
q = core.Pass(); q.aos, q.los, q.max_el = p.aos, p.los, 30
q.samples = [(0, -10, 5, 1800, 40), (20, 10, 5, 1800, -40)]   # 5 元组夹具
b5 = core.build_table([q], 14580000, 10.0, tz_hours=8)
assert struct.unpack_from("<hBHbH", b5, core.DPH_SAMPLE_OFF)[4] == 0
assert core.validate_table(blob) == [], core.validate_table(blob)
print("OK len=%d want=%d az=%s rows=%s" % (len(blob), want, azs, row))
