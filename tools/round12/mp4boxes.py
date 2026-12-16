"""Top level MP4 boxes of a file (where the moov sits, how big it is) without reading the media.
  python mp4boxes.py <file> [...]
"""
import os
import struct
import sys

for path in sys.argv[1:]:
    size = os.path.getsize(path)
    out = []
    with open(path, "rb") as f:
        pos = 0
        while pos < size:
            f.seek(pos)
            h = f.read(16)
            if len(h) < 8:
                break
            n, kind = struct.unpack(">I4s", h[:8])
            if n == 1:
                n = struct.unpack(">Q", h[8:16])[0]
            elif n == 0:
                n = size - pos
            out.append("%s@%d:%.1fMB" % (kind.decode("latin1"), pos, n / 1e6))
            pos += n
    print(os.path.basename(path), "%.1fGB" % (size / 1e9), " ".join(out), flush=True)
