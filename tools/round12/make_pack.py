"""Image files -> packs (JPEG bytes back to back + a jsonl index), ids = file names without extension.
  python make_pack.py <out prefix> <chunk> file [file ...] | @list.txt
"""
import json
import os
import sys

out, chunk = sys.argv[1], int(sys.argv[2])
files = []
for a in sys.argv[3:]:
    files += [line.strip() for line in open(a[1:])] if a.startswith("@") else [a]
files = [f for f in files if f]
for c0 in range(0, len(files), chunk):
    name = "%s_%03d" % (out, c0 // chunk)
    if os.path.exists(name + ".jsonl"):
        continue
    blobs, rows, off = [], [], 0
    for f in files[c0:c0 + chunk]:
        data = open(f, "rb").read()
        rows.append(json.dumps({"id": os.path.splitext(os.path.basename(f))[0], "off": off, "len": len(data)}))
        blobs.append(data)
        off += len(data)
    with open(name + ".pack", "wb") as fo:
        fo.write(b"".join(blobs))
    with open(name + ".jsonl", "w") as fo:
        fo.write("\n".join(rows) + "\n")
    print(name, len(rows), flush=True)
