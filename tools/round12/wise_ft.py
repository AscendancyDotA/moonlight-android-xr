"""Round 12 test 2: weight space ensembles of a fine-tune with the shipped ZipDepth (WiSE-FT, Wortsman et al. 2022):
weights = a * fine-tuned + (1 - a) * shipped for a few a, each measured on the fine-tune's held out anime episodes and
photo pack (finetune_zip.evaluate / sub_stats, same frames). Keeps the a with the lowest anime error whose photo error
stays within --photo-max (1.05 = 5 % over the shipped model) and saves it as zipdepth_anime_wise.pt + wise.json.

  /e/dev/iw3py.sh tools/round12/wise_ft.py <run dir> --anime <dense dir> --teach <teacher dir> --photos <packs dir>
      [--weights zipdepth_last.pt] [--alphas 1,0.8,0.6,0.5,0.4,0.3] [--subs mask|front]
"""
import functools
import glob
import json
import os
import sys

import torch

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import finetune_zip as fz  # noqa: E402
import zipembed  # noqa: E402


def main():
    run = sys.argv[1]
    dense, teach, photos = fz.arg("--anime", None), fz.arg("--teach", None), fz.arg("--photos", None)
    wname = fz.arg("--weights", "zipdepth_last.pt")
    alphas = [float(a) for a in fz.arg("--alphas", "1,0.8,0.6,0.5,0.4,0.3").split(",")]
    pmax = fz.arg("--photo-max", 1.05, float)
    n_a, n_p, n_s = fz.arg("--eval-anime", 40, int), fz.arg("--eval-photo", 120, int), fz.arg("--eval-subs", 60, int)
    files = json.load(open(os.path.join(dense, "files.json")))
    held = []
    for idx in sorted(glob.glob(os.path.join(dense, "meta", "*.jsonl"))):
        fid = os.path.basename(idx)[:-6]
        if os.path.exists(os.path.join(teach, fid + ".npz")) and any(h in files.get(fid, [""])[0]
                                                                      for h in fz.HOLD_DEFAULT):
            held.append(fz.Source(idx, teach, os.path.join(dense, "mask", fid + ".png")))
    psrcs = [fz.Source(i, teach) for i in sorted(glob.glob(os.path.join(photos, "coco_*.jsonl")))
             if os.path.exists(os.path.join(teach, os.path.basename(i)[:-6] + ".npz"))]
    phold = psrcs[-1:]
    for s in held + phold:  # read each pack once for all the evaluations
        s.load = functools.lru_cache(maxsize=1)(s.load)
    model = zipembed.load().model
    base = {k: v.detach().clone() for k, v in model.state_dict().items()}
    ft = torch.load(os.path.join(run, wname), map_location="cuda")
    rows = []
    base_p = None
    for a in [0.0] + alphas:
        sd = {k: (a * ft[k].float() + (1 - a) * base[k].float()).to(base[k].dtype)
              if base[k].is_floating_point() else base[k] for k in base}
        model.load_state_dict(sd)
        ea = fz.evaluate(model, held, None, n_a)
        ep = fz.evaluate(model, phold, None, n_p)
        st = fz.sub_stats(model, held, n_s)
        if a == 0.0:
            base_p = ep
        rows.append({"alpha": a, "anime": ea, "photo": ep, "photo_rel": ep / base_p, "subtitles": st})
        print("alpha %.2f: held anime %.4f, photos %.4f (%+.1f %%), subtitles %s" % (
            a, ea, ep, 100 * (ep / base_p - 1), st), flush=True)
    ok = [r for r in rows if r["alpha"] > 0 and r["photo"] <= base_p * pmax]
    pick = min(ok, key=lambda r: r["anime"]) if ok else None
    if pick:
        a = pick["alpha"]
        sd = {k: (a * ft[k].float() + (1 - a) * base[k].float()).to(base[k].dtype)
              if base[k].is_floating_point() else base[k] for k in base}
        torch.save(sd, os.path.join(run, "zipdepth_anime_wise.pt"))
    json.dump({"weights": wname, "rows": rows, "pick": pick}, open(os.path.join(run, "wise.json"), "w"), indent=1)
    print("pick", pick, flush=True)


if __name__ == "__main__":
    main()
