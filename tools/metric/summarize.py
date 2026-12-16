"""Aggregate eval/<set>.jsonl into the table (summary.json + markdown)."""
import json
import os
import sys

import numpy as np

root = sys.argv[1]
SETS = [("nyu", "NYUv2 test (indoor)", None), ("diode", "DIODE val indoor", "indoor"),
        ("diode", "DIODE val outdoor", "outdoor"), ("kitti", "KITTI val-sel (outdoor)", None),
        ("sintel", "Sintel (CGI)", None)]
MODELS = [("zip384", "Ours ZipDepth384+range"), ("zip512", "Ours ZipDepth512+range"),
          ("zip384_fit", "(ZipDepth384, range fitted to GT = ceiling)"),
          ("da2L_auto", "DA2-Metric-L auto"), ("da2L_oracle", "DA2-Metric-L right model"),
          ("da2S_auto", "DA2-Metric-S auto"), ("da3m", "DA3-Metric-L true focal"),
          ("da3m_guess", "DA3-Metric-L focal guess")]


def get(rec, m):
    if m.endswith("_oracle"):
        sz = m[3]
        return rec[f"da2{sz}_K"] if rec["kind"] == "outdoor" else (
            rec[f"da2{sz}_N"] if rec["kind"] == "indoor" else rec[f"da2{sz}_auto"])
    return rec.get(m)


out = {}
lines = []
for s, title, kind in SETS:
    import glob
    ps = glob.glob(os.path.join(root, "eval", s + ".jsonl")) + glob.glob(os.path.join(root, "eval", s + ".part*.jsonl"))
    if not ps:
        continue
    recs = [json.loads(line) for p in ps for line in open(p)]
    if kind:
        recs = [r for r in recs if r["kind"] == kind]
    out[title] = {"n": len(recs)}
    lines.append(f"\n### {title}  (n={len(recs)})\n")
    lines.append("| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias "
                 "| median-dist err | scale spread |")
    lines.append("|---|---|---|---|---|---|---|---|---|---|")
    for m, name in MODELS:
        rs = [get(r, m) for r in recs]
        rs = [r for r in rs if r]
        if not rs:
            continue
        a = lambda k: np.array([r[k] for r in rs])  # noqa: E731
        nr = a("near_p") / a("near_gt")
        mr = a("med_p") / a("med_gt")
        row = dict(absrel=a("absrel").mean(), d1=a("d1").mean(), rmse=a("rmse").mean(), absrel_s=a("absrel_s").mean(),
                   d1_s=a("d1_s").mean(), near_err=np.median(np.abs(nr - 1)), near_bias=np.median(nr),
                   med_err=np.median(np.abs(mr - 1)), scale_spread=np.std(np.log(mr)))
        out[title][m] = {k: float(v) for k, v in row.items()}
        lines.append(f"| {name} | {row['absrel']:.3f} | {row['d1']:.3f} | {row['rmse']:.2f} | {row['absrel_s']:.3f} | "
                     f"{row['d1_s']:.3f} | {100 * row['near_err']:.0f} % | ×{row['near_bias']:.2f} | "
                     f"{100 * row['med_err']:.0f} % | {row['scale_spread']:.2f} |")
json.dump(out, open(os.path.join(root, "summary.json"), "w"), indent=1)
open(os.path.join(root, "summary.md"), "w", encoding="utf-8").write("\n".join(lines))
print("\n".join(lines))
