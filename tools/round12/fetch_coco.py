"""A random subset of COCO train2017 photos without downloading the 18 GB zip: Python's zipfile on an HTTP range
reader (the central directory once, then each member's bytes). COCO images are CC-BY (Flickr) per the dataset's
terms; only frames for offline teacher labels.
  python fetch_coco.py <out dir> <count> [--threads 8]
writes <out>/coco_NNN.pack + .jsonl (id, off, len)
"""
import io
import json
import os
import random
import sys
import threading
import time
import urllib.request
import zipfile
from concurrent.futures import ThreadPoolExecutor

URL = "http://images.cocodataset.org/zips/train2017.zip"
PACK = 1000


class HttpRange(io.RawIOBase):
    def __init__(self, url):
        self.url = url
        req = urllib.request.Request(url, method="HEAD")
        self.size = int(urllib.request.urlopen(req, timeout=60).headers["Content-Length"])
        self.pos = 0

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, off, whence=0):
        self.pos = off if whence == 0 else self.pos + off if whence == 1 else self.size + off
        return self.pos

    def read(self, n=-1):
        if n is None or n < 0:
            n = self.size - self.pos
        if n == 0 or self.pos >= self.size:
            return b""
        end = min(self.size, self.pos + n) - 1
        for attempt in range(5):
            try:
                req = urllib.request.Request(self.url, headers={"Range": "bytes=%d-%d" % (self.pos, end)})
                data = urllib.request.urlopen(req, timeout=60).read()
                break
            except Exception:  # noqa: BLE001
                time.sleep(2 + 3 * attempt)
        else:
            raise IOError("range read failed")
        self.pos += len(data)
        return data

    def readinto(self, b):
        d = self.read(len(b))
        b[:len(d)] = d
        return len(d)


def main():
    out, count = sys.argv[1], int(sys.argv[2])
    threads = int(sys.argv[sys.argv.index("--threads") + 1]) if "--threads" in sys.argv else 8
    os.makedirs(out, exist_ok=True)
    t0 = time.time()
    cd = zipfile.ZipFile(io.BufferedReader(HttpRange(URL), buffer_size=1 << 20))
    infos = [i for i in cd.infolist() if i.filename.endswith(".jpg")]
    print(len(infos), "members, directory in %.0f s" % (time.time() - t0), flush=True)
    random.seed(12)
    pick = random.sample(infos, count)
    local = threading.local()

    def one(info):
        if not hasattr(local, "z"):
            local.z = zipfile.ZipFile(io.BufferedReader(HttpRange(URL), buffer_size=1 << 18))
        return "coco_" + os.path.splitext(os.path.basename(info.filename))[0], local.z.read(info)

    # Packs of PACK images back to back plus a jsonl index: E: is an IOPS bound disk where thousands of small
    # files crawl
    with ThreadPoolExecutor(threads) as ex:
        for c0 in range(0, count, PACK):
            name = os.path.join(out, "coco_%03d" % (c0 // PACK))
            if os.path.exists(name + ".jsonl"):
                continue
            blobs, rows, off = [], [], 0
            for id_, data in ex.map(one, pick[c0:c0 + PACK]):
                rows.append(json.dumps({"id": id_, "off": off, "len": len(data)}))
                blobs.append(data)
                off += len(data)
            with open(name + ".pack", "wb") as f:
                f.write(b"".join(blobs))
            with open(name + ".jsonl", "w") as f:
                f.write("\n".join(rows) + "\n")
            print(c0 + len(rows), "%.0f s" % (time.time() - t0), flush=True)
    print("done", count, "%.0f s" % (time.time() - t0), flush=True)


if __name__ == "__main__":
    main()
