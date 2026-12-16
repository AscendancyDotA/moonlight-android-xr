"""Read frames out of the owner's OBS recordings on the share without reading the whole file.

Two layouts are on the share:
  - OBS hybrid/fragmented MP4 (ftyp, a small moov, then moof+mdat fragments of ~1-2 s): the moov is read for the
    HEVC parameter sets (hvcC) and the video track id; a fragment found by scanning for 'moof' near a byte offset
    is parsed by hand (tfhd/trun: sample sizes, flags, data offset) and its samples are fed to a decoder
    from the fragment's first sync sample on. Only that fragment's bytes cross the network (~2-8 MB).
  - plain MP4 (remuxed, moov at the end): PyAV opens it (one read of the moov) and seeks.
"""
import io
import struct

import av


def iter_boxes(buf, start=0, end=None):
    pos = start
    end = len(buf) if end is None else end
    while pos + 8 <= end:
        n, kind = struct.unpack(">I4s", buf[pos:pos + 8])
        hdr = 8
        if n == 1:
            n = struct.unpack(">Q", buf[pos + 8:pos + 16])[0]
            hdr = 16
        elif n == 0:
            n = end - pos
        if n < 8:
            return
        yield pos, n, kind, hdr
        pos += n


def find_box(buf, path, start=0, end=None):
    """First box along path (list of 4cc) inside buf[start:end]; returns (pos, size, hdr) or None."""
    for pos, n, kind, hdr in iter_boxes(buf, start, end):
        if kind == path[0]:
            if len(path) == 1:
                return pos, n, hdr
            child = pos + hdr
            if kind == b"stsd":
                child += 8
            elif kind in (b"hvc1", b"hev1", b"avc1"):
                child += 78
            r = find_box(buf, path[1:], child, pos + n)
            if r is not None:
                return r
    return None


def all_boxes(buf, kind, start, end):
    return [(p, n, h) for p, n, k, h in iter_boxes(buf, start, end) if k == kind]


class FragReader:
    """Frames of a fragmented MP4 near byte offsets."""

    def __init__(self, path):
        self.path = path
        self.f = open(path, "rb")
        self.f.seek(0, 2)
        self.size = self.f.tell()
        self.f.seek(0)
        head = self.f.read(1 << 20)
        moov = find_box(head, [b"moov"])
        if moov is None:
            raise ValueError("no moov in head")
        mp, mn, mh = moov
        self.moov_end = mp + mn
        self.track, self.codec, self.extradata, self.timescale = None, None, None, None
        for tp, tn, th in all_boxes(head, b"trak", mp + mh, mp + mn):
            hdlr = find_box(head, [b"mdia", b"hdlr"], tp + th, tp + tn)
            if hdlr is None or head[hdlr[0] + hdlr[2] + 8:hdlr[0] + hdlr[2] + 12] != b"vide":
                continue
            tkhd = find_box(head, [b"tkhd"], tp + th, tp + tn)
            v = head[tkhd[0] + tkhd[2]]
            self.track = struct.unpack(">I", head[tkhd[0] + tkhd[2] + (20 if v == 1 else 12):][:4])[0]
            mdhd = find_box(head, [b"mdia", b"mdhd"], tp + th, tp + tn)
            v = head[mdhd[0] + mdhd[2]]
            self.timescale = struct.unpack(">I", head[mdhd[0] + mdhd[2] + (20 if v == 1 else 12):][:4])[0]
            for codec, ent, cfg in ((b"hevc", b"hvc1", b"hvcC"), (b"hevc", b"hev1", b"hvcC"),
                                    (b"h264", b"avc1", b"avcC")):
                c = find_box(head, [b"mdia", b"minf", b"stbl", b"stsd", ent, cfg], tp + th, tp + tn)
                if c is not None:
                    self.codec = codec.decode()
                    self.extradata = head[c[0] + c[2]:c[0] + c[1]]
                    break
        if self.track is None or self.codec is None:
            raise ValueError("no video track/codec config")
        self.trex_size = 0
        self.trex_flags = 0
        trex = find_box(head, [b"mvex", b"trex"], mp + mh, mp + mn)
        if trex is not None:
            b = trex[0] + trex[2]
            tid, _, _, dsize, dflags = struct.unpack(">IIIII", head[b + 4:b + 24])
            if tid == self.track:
                self.trex_size, self.trex_flags = dsize, dflags

    def _read(self, pos, n):
        self.f.seek(pos)
        return self.f.read(n)

    def _load_index(self):
        """Sync sample moof offsets of the video track from the mfra box at the end (None if absent)."""
        tail = self._read(self.size - 16, 16)
        if tail[4:8] != b"mfro":
            return None
        n = struct.unpack(">I", tail[12:16])[0]
        if not (16 < n < (64 << 20)):
            return None
        buf = self._read(self.size - n, n)
        if buf[4:8] != b"mfra":
            return None
        offs = []
        for p, bn, h in all_boxes(buf, b"tfra", 8, n):
            c = p + h
            v = buf[c]
            tid = struct.unpack(">I", buf[c + 4:c + 8])[0]
            ls = struct.unpack(">I", buf[c + 8:c + 12])[0]
            cnt = struct.unpack(">I", buf[c + 12:c + 16])[0]
            extra = ((ls >> 4) & 3) + 1 + ((ls >> 2) & 3) + 1 + (ls & 3) + 1
            q = c + 16
            w = 8 if v == 1 else 4
            for _ in range(cnt):
                if tid == self.track:
                    offs.append(int.from_bytes(buf[q + w:q + 2 * w], "big"))
                q += 2 * w + extra
        offs = sorted(set(offs))
        return offs or None

    def _moof_after(self, offset):
        """Byte position of the first video sync fragment at or after offset."""
        if not hasattr(self, "index"):
            try:
                self.index = self._load_index()
            except Exception:  # noqa: BLE001
                self.index = None
        if self.index:
            import bisect
            i = min(bisect.bisect_left(self.index, offset), len(self.index) - 1)
            return self.index[i]
        offset = max(self.moov_end, min(offset, self.size - (1 << 20)))
        for step in range(48):
            win = self._read(offset + step * (1 << 20), 1 << 20)
            i = 3
            while True:
                i = win.find(b"moof", i + 1)
                if i < 0:
                    break
                n = struct.unpack(">I", win[i - 4:i])[0]
                if win[i + 8:i + 12] == b"mfhd" and 64 < n < (1 << 21):
                    return offset + step * (1 << 20) + i - 4
        return None

    def _samples(self, moof_abs, buf):
        """Video samples of one fragment from its moof bytes: list of (position relative to the moof, size,
        dts in s, is_sync)."""
        n_moof = struct.unpack(">I", buf[:4])[0]
        out = []
        for tp, tn, th in all_boxes(buf, b"traf", 8, n_moof):
            tfhd = find_box(buf, [b"tfhd"], tp + th, tp + tn)
            b = tfhd[0] + tfhd[2]
            flags = int.from_bytes(buf[b + 1:b + 4], "big")
            tid = struct.unpack(">I", buf[b + 4:b + 8])[0]
            if tid != self.track:
                continue
            q = b + 8
            base = 0  # moof relative (default-base-is-moof) unless an explicit base offset
            explicit = False
            if flags & 0x1:
                base = struct.unpack(">Q", buf[q:q + 8])[0] - moof_abs
                explicit = True
                q += 8
            if flags & 0x2:
                q += 4
            dur = 0
            if flags & 0x8:
                dur = struct.unpack(">I", buf[q:q + 4])[0]
                q += 4
            dsize = self.trex_size
            if flags & 0x10:
                dsize = struct.unpack(">I", buf[q:q + 4])[0]
                q += 4
            dflags = self.trex_flags
            if flags & 0x20:
                dflags = struct.unpack(">I", buf[q:q + 4])[0]
                q += 4
            tfdt = find_box(buf, [b"tfdt"], tp + th, tp + tn)
            t0 = 0
            if tfdt is not None:
                c = tfdt[0] + tfdt[2]
                t0 = struct.unpack(">Q" if buf[c] == 1 else ">I", buf[c + 4:c + (12 if buf[c] == 1 else 8)])[0]
            _ = explicit
            for rp, rn, rh in all_boxes(buf, b"trun", tp + th, tp + tn):
                c = rp + rh
                tflags = int.from_bytes(buf[c + 1:c + 4], "big")
                count = struct.unpack(">I", buf[c + 4:c + 8])[0]
                q = c + 8
                data_off = 0
                if tflags & 0x1:
                    data_off = struct.unpack(">i", buf[q:q + 4])[0]
                    q += 4
                first_flags = None
                if tflags & 0x4:
                    first_flags = struct.unpack(">I", buf[q:q + 4])[0]
                    q += 4
                pos = base + data_off
                t = t0
                for k in range(count):
                    sd, ss, sf = dur, dsize, dflags
                    if tflags & 0x100:
                        sd = struct.unpack(">I", buf[q:q + 4])[0]
                        q += 4
                    if tflags & 0x200:
                        ss = struct.unpack(">I", buf[q:q + 4])[0]
                        q += 4
                    if tflags & 0x400:
                        sf = struct.unpack(">I", buf[q:q + 4])[0]
                        q += 4
                    if tflags & 0x800:
                        q += 4
                    if k == 0 and first_flags is not None:
                        sf = first_flags
                    sync = not (sf >> 16) & 1
                    out.append((pos, ss, t / self.timescale, sync))
                    pos += ss
                    t += sd
        return out

    def frames_near(self, offset, pair_s=0.5):
        """First sync frame of the first sync fragment after offset (and one about pair_s later in the same
        fragment, or None): ((rgb ndarray, t), (rgb, t) | None). Reads the moof and only the samples needed."""
        mp_ = self._moof_after(offset)
        if mp_ is None:
            return None
        head = self._read(mp_, 64 << 10)
        n_moof, kind = struct.unpack(">I4s", head[:8])
        if kind != b"moof":
            return None
        if n_moof > len(head):
            head = self._read(mp_, n_moof)
        samples = self._samples(mp_, head[:n_moof])
        k0 = next((i for i, s in enumerate(samples) if s[3]), None)
        if k0 is None:
            return None
        want = samples[k0][2] + pair_s
        k1 = k0
        while k1 + 1 < len(samples) and samples[k1][2] < want + 0.05:
            k1 += 1
        lo = samples[k0][0]
        hi = max(s[0] + s[1] for s in samples[k0:k1 + 1])
        data = self._read(mp_ + lo, hi - lo)
        ctx = av.CodecContext.create(self.codec, "r")
        ctx.extradata = self.extradata  # frame threading (thread_type AUTO) hangs here
        first, pair = None, None
        for pos, size, t, _ in samples[k0:k1 + 1]:
            chunk = data[pos - lo:pos - lo + size]
            if len(chunk) < size:
                break
            pk = av.Packet(chunk)
            pk.pts = int(round(t * 1e6))
            try:
                frames = ctx.decode(pk)
            except av.error.InvalidDataError:
                continue
            for fr in frames:
                ft = fr.pts / 1e6 if fr.pts is not None else t
                if first is None:
                    first = (fr.to_ndarray(format="rgb24"), ft)
                elif pair is None and ft >= want:
                    pair = (fr.to_ndarray(format="rgb24"), ft)
            if pair is not None:
                break
        if first is None:
            return None
        return first, pair

    def close(self):
        self.f.close()


class PlainReader:
    """Frames of a plain MP4 (moov anywhere) by seeking with PyAV."""

    def __init__(self, path):
        self.c = av.open(path)
        self.v = self.c.streams.video[0]
        self.duration = float(self.c.duration / 1e6) if self.c.duration else float(self.v.duration * self.v.time_base)

    def frames_at(self, t, pair_s=0.5):
        self.c.seek(int(t / self.v.time_base), stream=self.v, backward=True, any_frame=False)
        first, pair = None, None
        for fr in self.c.decode(self.v):
            ft = float(fr.pts * self.v.time_base)
            if first is None:
                first = (fr.to_ndarray(format="rgb24"), ft)
                want = ft + pair_s
            elif ft >= want:
                pair = (fr.to_ndarray(format="rgb24"), ft)
                break
            if ft > first[1] + pair_s + 1.0:
                break
        return first, pair

    def close(self):
        self.c.close()


def open_reader(path):
    with open(path, "rb") as f:
        head = f.read(64 << 10)
    kinds = [k for _, _, k, _ in iter_boxes(head)]
    if b"moov" in kinds and b"moof" in kinds:
        return FragReader(path)
    return PlainReader(path)


if __name__ == "__main__":
    import sys
    import time

    from PIL import Image

    r = open_reader(sys.argv[1])
    print(type(r).__name__, getattr(r, "codec", None), getattr(r, "track", None), getattr(r, "timescale", None))
    for k, x in enumerate(sys.argv[2:]):
        t = time.time()
        if isinstance(r, FragReader):
            res = r.frames_near(int(float(x) * 1e9))
        else:
            res = r.frames_at(float(x))
        print(x, "s", round(time.time() - t, 2), None if res is None else [(a[0].shape, round(a[1], 2)) for a in res
                                                                         if a is not None])
        if res and res[0] is not None:
            Image.fromarray(res[0][0]).save("probe_%d.jpg" % k)
    _ = io
