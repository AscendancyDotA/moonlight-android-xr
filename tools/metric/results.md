# Metric depth on ground truth (16.12.2026)

Ours = ZipDepth (shipped resizable fp16 export, CPU) + the round 11 learned range (xr_rangenet.h through xr_depthrange.c),
metres per texel = nearM (1 + shift) / (x + shift). Its network was trained against Depth Anything V2 Metric Large
(Hypersim, Virtual KITTI where the Hypersim median is beyond 8 m). No per picture scale unless marked scale-fit
(median ratio). Nearest = 2nd percentile of the GT-valid pixels, error = median over pictures of |pred/gt - 1|,
bias = median of pred/gt, scale spread = std of ln(median ratio). Caps: NYU 10 m (Eigen crop), DIODE indoor 10 m,
outdoor/KITTI/Sintel 80 m. DA3-Metric metres = focal_px * out / 300 (true focal, or a 65 degree horizontal FOV guess).

### NYUv2 test (indoor)  (n=654)

| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|---|---|
| Ours ZipDepth384+range | 0.470 | 0.385 | 1.30 | 0.115 | 0.867 | 36 % | ×1.35 | 30 % | 0.35 |
| Ours ZipDepth512+range | 0.382 | 0.442 | 1.09 | 0.121 | 0.850 | 31 % | ×1.26 | 24 % | 0.34 |
| (ZipDepth384, range fitted to GT = ceiling) | 0.092 | 0.916 | 0.39 | 0.100 | 0.900 | 4 % | ×1.04 | 2 % | 0.05 |
| DA2-Metric-L auto | 0.215 | 0.678 | 0.66 | 0.068 | 0.947 | 22 % | ×1.21 | 18 % | 0.10 |
| DA2-Metric-L right model | 0.215 | 0.678 | 0.66 | 0.068 | 0.947 | 22 % | ×1.21 | 18 % | 0.10 |
| DA2-Metric-S auto | 0.218 | 0.668 | 0.65 | 0.090 | 0.910 | 24 % | ×1.24 | 16 % | 0.13 |
| DA3-Metric-L true focal | 0.078 | 0.950 | 0.34 | 0.060 | 0.955 | 6 % | ×1.03 | 5 % | 0.07 |
| DA3-Metric-L focal guess | 0.093 | 0.941 | 0.38 | 0.060 | 0.955 | 6 % | ×0.99 | 7 % | 0.07 |

### DIODE val indoor  (n=325)

| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|---|---|
| Ours ZipDepth384+range | 0.469 | 0.254 | 1.91 | 0.131 | 0.843 | 38 % | ×0.83 | 39 % | 0.67 |
| Ours ZipDepth512+range | 0.473 | 0.265 | 1.91 | 0.142 | 0.829 | 37 % | ×0.83 | 38 % | 0.66 |
| (ZipDepth384, range fitted to GT = ceiling) | 0.103 | 0.891 | 0.51 | 0.109 | 0.881 | 6 % | ×1.05 | 2 % | 0.08 |
| DA2-Metric-L auto | 0.221 | 0.531 | 0.92 | 0.084 | 0.921 | 18 % | ×0.88 | 18 % | 0.24 |
| DA2-Metric-L right model | 0.219 | 0.531 | 0.91 | 0.082 | 0.922 | 19 % | ×0.87 | 18 % | 0.24 |
| DA2-Metric-S auto | 0.265 | 0.475 | 1.12 | 0.102 | 0.889 | 22 % | ×0.91 | 21 % | 0.37 |
| DA3-Metric-L true focal | 0.325 | 0.123 | 1.27 | 0.078 | 0.935 | 31 % | ×0.69 | 32 % | 0.15 |
| DA3-Metric-L focal guess | 0.386 | 0.050 | 1.48 | 0.078 | 0.935 | 38 % | ×0.62 | 38 % | 0.15 |

### DIODE val outdoor  (n=446)

| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|---|---|
| Ours ZipDepth384+range | 0.734 | 0.063 | 12.90 | 0.479 | 0.632 | 54 % | ×0.56 | 61 % | 0.72 |
| Ours ZipDepth512+range | 0.732 | 0.059 | 13.07 | 0.480 | 0.633 | 54 % | ×0.55 | 62 % | 0.69 |
| (ZipDepth384, range fitted to GT = ceiling) | 0.339 | 0.591 | 7.66 | 0.424 | 0.650 | 30 % | ×1.30 | 8 % | 0.25 |
| DA2-Metric-L auto | 0.630 | 0.171 | 8.90 | 0.401 | 0.667 | 45 % | ×0.90 | 41 % | 0.48 |
| DA2-Metric-L right model | 0.741 | 0.338 | 7.49 | 0.427 | 0.618 | 67 % | ×1.67 | 33 % | 0.41 |
| DA2-Metric-S auto | 0.582 | 0.175 | 9.25 | 0.409 | 0.651 | 46 % | ×0.93 | 39 % | 0.45 |
| DA3-Metric-L true focal | 0.515 | 0.131 | 8.12 | 0.389 | 0.683 | 35 % | ×0.94 | 31 % | 0.30 |
| DA3-Metric-L focal guess | 0.537 | 0.094 | 8.83 | 0.389 | 0.683 | 39 % | ×0.85 | 37 % | 0.30 |

### KITTI val-sel (outdoor)  (n=500)

| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|---|---|
| Ours ZipDepth384+range | 0.723 | 0.001 | 15.21 | 0.144 | 0.779 | 69 % | ×0.31 | 72 % | 0.19 |
| Ours ZipDepth512+range | 0.728 | 0.001 | 15.34 | 0.149 | 0.769 | 69 % | ×0.31 | 72 % | 0.19 |
| (ZipDepth384, range fitted to GT = ceiling) | 0.124 | 0.853 | 4.59 | 0.128 | 0.842 | 3 % | ×1.03 | 2 % | 0.04 |
| DA2-Metric-L auto | 0.539 | 0.054 | 11.75 | 0.092 | 0.900 | 54 % | ×0.46 | 55 % | 0.23 |
| DA2-Metric-L right model | 0.105 | 0.896 | 3.48 | 0.098 | 0.917 | 4 % | ×1.03 | 6 % | 0.07 |
| DA2-Metric-S auto | 0.571 | 0.029 | 12.86 | 0.144 | 0.784 | 54 % | ×0.46 | 57 % | 0.19 |
| DA3-Metric-L true focal | 0.082 | 0.955 | 2.67 | 0.069 | 0.965 | 11 % | ×0.89 | 4 % | 0.05 |
| DA3-Metric-L focal guess | 0.277 | 0.446 | 6.14 | 0.068 | 0.965 | 18 % | ×1.18 | 29 % | 0.05 |

### Sintel (CGI)  (n=1045)

| model | AbsRel | δ1 | RMSE m | AbsRel scale-fit | δ1 scale-fit | nearest err (med) | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|---|---|
| Ours ZipDepth384+range | 1.648 | 0.119 | 9.17 | 0.345 | 0.577 | 87 % | ×1.70 | 75 % | 1.22 |
| Ours ZipDepth512+range | 1.665 | 0.108 | 9.16 | 0.361 | 0.566 | 88 % | ×1.77 | 78 % | 1.21 |
| (ZipDepth384, range fitted to GT = ceiling) | 0.271 | 0.628 | 5.45 | 0.322 | 0.607 | 11 % | ×1.06 | 8 % | 0.19 |
| DA2-Metric-L auto | 0.553 | 0.185 | 8.40 | 0.284 | 0.608 | 41 % | ×0.86 | 50 % | 0.91 |
| DA2-Metric-L right model | 0.553 | 0.185 | 8.40 | 0.284 | 0.608 | 41 % | ×0.86 | 50 % | 0.91 |
| DA2-Metric-S auto | 0.770 | 0.148 | 9.39 | 0.364 | 0.522 | 51 % | ×0.58 | 62 % | 1.16 |
| DA3-Metric-L true focal | 0.533 | 0.230 | 7.50 | 0.254 | 0.668 | 37 % | ×0.86 | 48 % | 0.87 |
| DA3-Metric-L focal guess | 0.470 | 0.266 | 8.32 | 0.254 | 0.668 | 36 % | ×0.82 | 37 % | 0.90 |

## Stability (per frame median |d ln|, % ; drift = std of ln over the clip, %)

| clip | model | median m | jitter median | drift median | jitter nearest | drift nearest |
|---|---|---|---|---|---|---|
| tos_out | zip384_raw | 4.86 | 3.39 | 12.2 | 1.90 | 4.9 |
| tos_out | zip384_app1s | 4.65 | 0.44 | 9.2 | 0.49 | 2.3 |
| tos_out | zip512_raw | 4.25 | 2.03 | 7.6 | 1.37 | 4.2 |
| tos_out | zip512_app1s | 4.10 | 0.42 | 6.7 | 0.51 | 2.8 |
| tos_out | da2L_auto | 7.50 | 0.31 | 0.7 | 0.37 | 1.1 |
| tos_out | da2S_auto | 4.07 | 0.78 | 2.6 | 0.76 | 4.8 |
| tos_out | da3m_guess | 11.01 | 0.46 | 2.6 | 0.40 | 2.1 |
| tos_in | zip384_raw | 2.79 | 7.15 | 29.3 | 6.50 | 16.2 |
| tos_in | zip384_app1s | 2.88 | 1.88 | 18.3 | 3.67 | 11.8 |
| tos_in | zip512_raw | 3.37 | 9.26 | 40.7 | 7.09 | 26.1 |
| tos_in | zip512_app1s | 3.20 | 2.26 | 25.3 | 2.55 | 17.4 |
| tos_in | da2L_auto | 1.90 | 2.04 | 8.5 | 8.39 | 27.9 |
| tos_in | da2S_auto | 0.62 | 3.65 | 27.7 | 3.82 | 28.1 |
| tos_in | da3m_guess | 1.28 | 2.31 | 6.8 | 1.95 | 9.5 |
| st_alley | zip384_raw | 1.59 | 1.47 | 23.0 | 0.69 | 7.3 |
| st_alley | zip384_app1s | 1.60 | 0.39 | 9.1 | 0.91 | 3.0 |
| st_alley | zip512_raw | 1.44 | 1.16 | 28.1 | 0.66 | 10.9 |
| st_alley | zip512_app1s | 1.45 | 0.60 | 11.7 | 0.57 | 2.8 |
| st_alley | da2L_auto | 3.34 | 0.67 | 42.0 | 1.06 | 34.6 |
| st_alley | da2S_auto | 2.27 | 1.66 | 55.4 | 1.87 | 28.7 |
| st_alley | da3m_guess | 3.87 | 1.12 | 29.5 | 0.85 | 11.9 |

Sintel with GT (per sequence, median over 23 sequences; ln(pred/gt median) per frame, raw per map):

| model | scale jitter %/frame | scale drift % | nearest jitter %/frame |
|---|---|---|---|
| zip384 | 9.74 | 24.2 | 5.95 |
| zip512 | 9.59 | 21.9 | 6.38 |
| da2L_auto | 3.45 | 18.2 | 4.27 |
| da2S_auto | 6.31 | 28.7 | 6.05 |
| da3m | 3.11 | 12.9 | 3.85 |
| da3m_guess | 3.11 | 12.9 | 3.85 |

## Cost (flops.py, torch FlopCounterMode; 3090 fp16 batch 1)

| model | params | GFLOP @384x512 (378x504) | GFLOP @512 short | 3090 ms |
|---|---|---|---|---|
| ZipDepth | 6.1 M | 7.8 | 13.6 | 17 (launch bound) |
| DA2-Metric-S | 24.8 M | 57 | 107 | 17-19 |
| DA2-Metric-L | 335 M | 795 | 1483 | 44-71 |
| DA3-Metric-L | 334 M | 809 | 1438 | 47-81 |
