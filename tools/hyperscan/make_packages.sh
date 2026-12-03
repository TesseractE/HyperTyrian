#!/usr/bin/env bash
set -euo pipefail

ROOT="/home/antigravity/hypertyrian"
DIST="$ROOT/dist"
STAGE="/tmp/hypertyrian_iso_stage"

rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -p "$ROOT/opentyrian/build_hyperscan/HYPER.EXE" "$STAGE/HYPER.EXE"
cp -p "$DIST/README.TXT" "$STAGE/README.TXT"
cp -p "$DIST/RFID_CARDS.TXT" "$STAGE/RFID_CARDS.TXT"
cp -p "$ROOT/data/tyrian2000_clean/"* "$STAGE/"

rm -f "$DIST/HyperTyrian.iso"
xorriso -as mkisofs \
  -V XM_HYPERTYRIAN \
  -iso-level 3 \
  -r \
  -o "$DIST/HyperTyrian.iso" \
  "$STAGE"

rm -rf "$STAGE"

# Verify clean single-session sbsector=0 strict ISO9660 (exact match to Nov 30 working disc)
# and confirm the 9 strict_iso_alias() files match their exact source bytes.
python3 - "$DIST/HyperTyrian.iso" "$ROOT/data/tyrian2000_clean" <<'EOF'
import hashlib, os, re, sys
path, data_dir = sys.argv[1], sys.argv[2]
with open(path, "rb") as f:
    data = f.read()
assert len(data) % 2048 == 0, "ISO size not sector-aligned"
nsec = len(data) // 2048
pvd = data[16*2048:17*2048]
assert pvd[0] == 1 and pvd[1:6] == b"CD001", "Missing PVD at sector 16"
vol_id = pvd[40:72].decode("ascii").strip()
vol_sz = int.from_bytes(pvd[80:84], "little")
root_lba = int.from_bytes(pvd[156+2:156+6], "little")
root_sz = int.from_bytes(pvd[156+10:156+14], "little")
assert vol_id == "XM_HYPERTYRIAN", f"Bad vol_id: {vol_id}"
assert vol_sz == nsec, f"PVD vol_sz ({vol_sz}) != file sectors ({nsec})"
assert root_lba == 18, f"Unexpected root_lba ({root_lba} != 18; multi-session?)"

strict_re = re.compile(r"^[A-Z0-9_]+\.[A-Z0-9_]+;1$")
rd = data[root_lba*2048:root_lba*2048+root_sz]
pos, entries = 0, {}
while pos < len(rd):
    rlen = rd[pos]
    if rlen == 0:
        pos = ((pos // 2048) + 1) * 2048
        continue
    flags = rd[pos+25]
    nlen = rd[pos+32]
    name = rd[pos+33:pos+33+nlen].decode("latin1")
    lba = int.from_bytes(rd[pos+2:pos+6], "little")
    sz = int.from_bytes(rd[pos+10:pos+14], "little")
    pos += rlen
    if (flags & 2) or name in ("\x00", "\x01"):
        continue
    assert strict_re.match(name), f"Non-strict ISO9660 filename: {name!r}"
    entries[name] = (lba, sz)

assert "HYPER.EXE;1" in entries, "HYPER.EXE;1 not found in root directory"
assert len(entries) == 85, f"Expected 85 files, got {len(entries)}"

expected_aliases = {
    "NEWSH_0.SHP;1": "newsh#.shp",
    "NEWSH_1.SHP;1": "newsh$.shp",
    "NEWSH_2.SHP;1": "newsh%.shp",
    "NEWSH_3.SHP;1": "newsh'.shp",
    "NEWSH_4.SHP;1": "newsh(.shp",
    "NEWSH_5.SHP;1": "newsh@.shp",
    "NEWSH_6.SHP;1": "newsh^.shp",
    "NEWSH_7.SHP;1": "newsh~.shp",
    "SHAPES_.DAT;1": "shapes).dat",
}
for iso_name, src_name in expected_aliases.items():
    assert iso_name in entries, f"Missing strict alias {iso_name}"
    lba, sz = entries[iso_name]
    iso_bytes = data[lba*2048 : lba*2048 + sz]
    with open(os.path.join(data_dir, src_name), "rb") as sf:
        src_bytes = sf.read()
    assert hashlib.sha256(iso_bytes).digest() == hashlib.sha256(src_bytes).digest(), \
        f"Alias mismatch: {iso_name} does not match {src_name}!"

print(f"PASS: Strict ISO9660 verified (vol={vol_id}, sectors={nsec}, files={len(entries)}, root_lba={root_lba}, 9/9 aliases SHA-256 matched)")
EOF

chdman createcd -f -i "$DIST/HyperTyrian.iso" -o "$DIST/HyperTyrian.chd"

rm -rf /tmp/hypertyrian_usb_stage
mkdir -p /tmp/hypertyrian_usb_stage
unzip -q "$DIST/HyperTyrian_USBTest.zip" -d /tmp/hypertyrian_usb_stage
cp "$ROOT/opentyrian/build_hyperscan_usb/HYPER.EXE" /tmp/hypertyrian_usb_stage/apps/HYPRTYR/HYPER.EXE
rm -f "$DIST/HyperTyrian_USBTest.zip"
(cd /tmp/hypertyrian_usb_stage && zip -rq "$DIST/HyperTyrian_USBTest.zip" .)
rm -rf /tmp/hypertyrian_usb_stage
echo "All packages rebuilt cleanly."
