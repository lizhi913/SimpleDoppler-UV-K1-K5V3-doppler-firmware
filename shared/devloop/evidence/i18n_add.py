
import io, json
P = "pctool/app/lang_en.json"
d = json.load(io.open(P, encoding="utf-8"))
add = {
 "表区 0x{lo:06X}..0x{hi:06X}（{k} KiB，{s} 扇区）":
   "Table region 0x{lo:06X}..0x{hi:06X} ({k} KiB, {s} sectors)",
 "表地址重定位失败：{e}": "Table address relocation failed: {e}",
 "电台拒读 0x{addr:06X}（Status={st}，回包 Size=0）：这个地址不在电台认识的表区里。工具会自己试两条线（6.3 线 0x162000..0x172000、7.0 线 0x1BA000..0x1CA000），还在报这句说明这条线是探测时剩的最后一条 —— 先确认电台刷的是带过境表的固件（0x076A 能握手）。":
   "Radio refused to read 0x{addr:06X} (Status={st}, reply Size=0): this address is not a table region the radio knows. The tool probes both lines itself (6.3 line 0x162000..0x172000, 7.0 line 0x1BA000..0x1CA000); seeing this means the line being probed is the last one left — check that the radio runs firmware with the pass table (0x076A handshakes).",
 "两条固件线的表区都读不到（{errs}）：先确认电台刷的是带过境表的固件":
   "Neither firmware line's table region could be read ({errs}): check that the radio runs firmware with the pass table",
 "未知表区起点 0x{base:06X}（只认 0x{a:06X} / 0x{b:06X}）":
   "Unknown table region start 0x{base:06X} (only 0x{a:06X} / 0x{b:06X} are known)",
 "表格式版本 {ver}，本工具支持 {lo}~{want}":
   "Table format version {ver}; this tool supports {lo}~{want}",
}
for k, v in add.items():
    d.setdefault(k, v)
with io.open(P, "w", encoding="utf-8", newline="\n") as f:
    json.dump(d, f, ensure_ascii=False, indent=2)
    f.write("\n")
print("keys", len(d))
