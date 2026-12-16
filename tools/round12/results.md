# Round 12: real metres from the learned range (16.12.2026)

Same ground truth sets, pictures and metrics as tools/metric/results.md (true metric, no per picture scale).
Teacher: Depth Anything 3 Metric Large (Apache-2.0) at a fixed horizontal FOV; training frames: 18,442 frames of the owner's
game recordings (120 recordings, F:, HUD masked, +0.5 s pair frames), 23,000 COCO photos (train 20k + val 3k), 4,263
open-film frames (Tears of Steel minus the clip windows, BBB, Elephants Dream, Cosmos Laundromat, Agent 327, Spring,
Hero, Coffee Run, Glass Half, Caminandes 2, Morevna 3), 3,942 anime frames (metric weight 0.1, pair term full), 250
desktops (flat label) = 49,897 frames x 3 depth sizes. Head = MLP on 64 quantiles + log spread + 576-d ZipDepth encoder
summary (means of stage 3/4), exported as the depth model's second output. C == torch to 1.4e-6 (parity.py).

### nyu

| model | size | AbsRel | δ1 | nearest err | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|
| R11 (shipped round 11) | 384 | 0.470 | 0.385 | 36 % | ×1.35 | 30 % | 0.35 |
| R11 (shipped round 11) | 512 | 0.382 | 0.442 | 31 % | ×1.26 | 24 % | 0.34 |
| R12 head, FOV 65 (shipped) | 384 | 0.187 | 0.691 | 14 % | ×1.01 | 12 % | 0.20 |
| R12 head, FOV 65 (shipped) | 512 | 0.220 | 0.666 | 16 % | ×1.09 | 13 % | 0.23 |
| R12 head, FOV 60 | 384 | 0.215 | 0.667 | 18 % | ×1.15 | 13 % | 0.21 |
| R12 head, FOV 60 | 512 | 0.245 | 0.634 | 24 % | ×1.21 | 15 % | 0.22 |
| R12 interim (histogram only), FOV 65 | 384 | 0.319 | 0.406 | 27 % | ×1.05 | 25 % | 0.35 |
| R12 interim (histogram only), FOV 65 | 512 | 0.312 | 0.387 | 27 % | ×0.95 | 24 % | 0.34 |
| R12 interim, FOV 60 | 384 | 0.342 | 0.443 | 27 % | ×1.19 | 23 % | 0.34 |
| R12 interim, FOV 60 | 512 | 0.321 | 0.442 | 28 % | ×1.09 | 22 % | 0.35 |
| R12 head FOV 60, no pair term | 384 | 0.197 | 0.672 | 16 % | ×1.08 | 13 % | 0.21 |
| R12 head FOV 60, no pair term | 512 | 0.223 | 0.659 | 18 % | ×1.13 | 14 % | 0.22 |
| R12 head FOV 60, no anime | 384 | 0.249 | 0.599 | 22 % | ×1.18 | 17 % | 0.21 |
| R12 head FOV 60, no anime | 512 | 0.274 | 0.564 | 28 % | ×1.26 | 19 % | 0.22 |
| DA3-Metric-L true focal | – | 0.078 | 0.950 | 6 % | ×1.03 | 5 % | 0.07 |
| DA3-Metric-L 65° guess | – | 0.093 | 0.941 | 6 % | ×0.99 | 7 % | 0.07 |
| DA2-Metric-L auto | – | 0.215 | 0.678 | 22 % | ×1.21 | 18 % | 0.10 |

### diode_in

| model | size | AbsRel | δ1 | nearest err | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|
| R11 (shipped round 11) | 384 | 0.469 | 0.254 | 38 % | ×0.83 | 39 % | 0.67 |
| R11 (shipped round 11) | 512 | 0.473 | 0.265 | 37 % | ×0.83 | 38 % | 0.66 |
| R12 head, FOV 65 (shipped) | 384 | 0.363 | 0.287 | 31 % | ×0.75 | 32 % | 0.40 |
| R12 head, FOV 65 (shipped) | 512 | 0.377 | 0.230 | 35 % | ×0.71 | 34 % | 0.38 |
| R12 head, FOV 60 | 384 | 0.349 | 0.347 | 32 % | ×0.86 | 29 % | 0.42 |
| R12 head, FOV 60 | 512 | 0.363 | 0.286 | 33 % | ×0.78 | 31 % | 0.40 |
| R12 interim (histogram only), FOV 65 | 384 | 0.435 | 0.229 | 44 % | ×0.62 | 39 % | 0.61 |
| R12 interim (histogram only), FOV 65 | 512 | 0.450 | 0.209 | 47 % | ×0.57 | 42 % | 0.60 |
| R12 interim, FOV 60 | 384 | 0.427 | 0.273 | 40 % | ×0.68 | 37 % | 0.62 |
| R12 interim, FOV 60 | 512 | 0.448 | 0.242 | 41 % | ×0.66 | 38 % | 0.62 |
| R12 head FOV 60, no pair term | 384 | 0.346 | 0.343 | 30 % | ×0.82 | 29 % | 0.40 |
| R12 head FOV 60, no pair term | 512 | 0.370 | 0.261 | 32 % | ×0.77 | 33 % | 0.39 |
| R12 head FOV 60, no anime | 384 | 0.353 | 0.334 | 31 % | ×0.83 | 29 % | 0.42 |
| R12 head FOV 60, no anime | 512 | 0.365 | 0.275 | 34 % | ×0.76 | 31 % | 0.40 |
| DA3-Metric-L true focal | – | 0.325 | 0.123 | 31 % | ×0.69 | 32 % | 0.15 |
| DA3-Metric-L 65° guess | – | 0.386 | 0.050 | 38 % | ×0.62 | 38 % | 0.15 |
| DA2-Metric-L auto | – | 0.221 | 0.531 | 18 % | ×0.88 | 18 % | 0.24 |

### diode_out

| model | size | AbsRel | δ1 | nearest err | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|
| R11 (shipped round 11) | 384 | 0.734 | 0.063 | 54 % | ×0.56 | 61 % | 0.72 |
| R11 (shipped round 11) | 512 | 0.732 | 0.059 | 54 % | ×0.55 | 62 % | 0.69 |
| R12 head, FOV 65 (shipped) | 384 | 0.593 | 0.170 | 39 % | ×0.93 | 42 % | 0.48 |
| R12 head, FOV 65 (shipped) | 512 | 0.595 | 0.157 | 39 % | ×0.91 | 43 % | 0.50 |
| R12 head, FOV 60 | 384 | 0.581 | 0.172 | 38 % | ×1.02 | 37 % | 0.39 |
| R12 head, FOV 60 | 512 | 0.580 | 0.163 | 37 % | ×1.04 | 38 % | 0.40 |
| R12 interim (histogram only), FOV 65 | 384 | 0.744 | 0.032 | 61 % | ×0.43 | 77 % | 0.74 |
| R12 interim (histogram only), FOV 65 | 512 | 0.744 | 0.032 | 61 % | ×0.43 | 76 % | 0.73 |
| R12 interim, FOV 60 | 384 | 0.740 | 0.032 | 61 % | ×0.44 | 77 % | 0.73 |
| R12 interim, FOV 60 | 512 | 0.738 | 0.033 | 60 % | ×0.44 | 76 % | 0.73 |
| R12 head FOV 60, no pair term | 384 | 0.580 | 0.176 | 37 % | ×1.00 | 37 % | 0.42 |
| R12 head FOV 60, no pair term | 512 | 0.579 | 0.180 | 36 % | ×1.03 | 38 % | 0.43 |
| R12 head FOV 60, no anime | 384 | 0.588 | 0.165 | 37 % | ×0.97 | 39 % | 0.42 |
| R12 head FOV 60, no anime | 512 | 0.585 | 0.160 | 35 % | ×1.00 | 39 % | 0.43 |
| DA3-Metric-L true focal | – | 0.515 | 0.131 | 35 % | ×0.94 | 31 % | 0.30 |
| DA3-Metric-L 65° guess | – | 0.537 | 0.094 | 39 % | ×0.85 | 37 % | 0.30 |
| DA2-Metric-L auto | – | 0.630 | 0.171 | 45 % | ×0.90 | 41 % | 0.48 |

### kitti

| model | size | AbsRel | δ1 | nearest err | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|
| R11 (shipped round 11) | 384 | 0.723 | 0.001 | 69 % | ×0.31 | 72 % | 0.19 |
| R11 (shipped round 11) | 512 | 0.728 | 0.001 | 69 % | ×0.31 | 72 % | 0.19 |
| R12 head, FOV 65 (shipped) | 384 | 0.239 | 0.419 | 15 % | ×0.87 | 20 % | 0.14 |
| R12 head, FOV 65 (shipped) | 512 | 0.238 | 0.445 | 14 % | ×0.89 | 17 % | 0.16 |
| R12 head, FOV 60 | 384 | 0.264 | 0.362 | 15 % | ×0.86 | 22 % | 0.14 |
| R12 head, FOV 60 | 512 | 0.241 | 0.441 | 13 % | ×0.89 | 17 % | 0.14 |
| R12 interim (histogram only), FOV 65 | 384 | 0.700 | 0.001 | 63 % | ×0.37 | 70 % | 0.38 |
| R12 interim (histogram only), FOV 65 | 512 | 0.693 | 0.005 | 63 % | ×0.37 | 70 % | 0.39 |
| R12 interim, FOV 60 | 384 | 0.715 | 0.000 | 62 % | ×0.38 | 70 % | 0.35 |
| R12 interim, FOV 60 | 512 | 0.708 | 0.001 | 62 % | ×0.38 | 69 % | 0.35 |
| R12 head FOV 60, no pair term | 384 | 0.225 | 0.451 | 13 % | ×0.88 | 17 % | 0.12 |
| R12 head FOV 60, no pair term | 512 | 0.192 | 0.602 | 9 % | ×0.94 | 11 % | 0.14 |
| R12 head FOV 60, no anime | 384 | 0.249 | 0.391 | 13 % | ×0.87 | 20 % | 0.11 |
| R12 head FOV 60, no anime | 512 | 0.246 | 0.420 | 13 % | ×0.89 | 18 % | 0.13 |
| DA3-Metric-L true focal | – | 0.082 | 0.955 | 11 % | ×0.89 | 4 % | 0.05 |
| DA3-Metric-L 65° guess | – | 0.277 | 0.446 | 18 % | ×1.18 | 29 % | 0.05 |
| DA2-Metric-L auto | – | 0.539 | 0.054 | 54 % | ×0.46 | 55 % | 0.23 |

### sintel

| model | size | AbsRel | δ1 | nearest err | nearest bias | median-dist err | scale spread |
|---|---|---|---|---|---|---|---|
| R11 (shipped round 11) | 384 | 1.648 | 0.119 | 87 % | ×1.70 | 75 % | 1.22 |
| R11 (shipped round 11) | 512 | 1.665 | 0.108 | 88 % | ×1.77 | 78 % | 1.21 |
| R12 head, FOV 65 (shipped) | 384 | 0.588 | 0.212 | 44 % | ×1.06 | 47 % | 0.98 |
| R12 head, FOV 65 (shipped) | 512 | 0.609 | 0.219 | 48 % | ×1.00 | 46 % | 0.99 |
| R12 head, FOV 60 | 384 | 0.609 | 0.224 | 45 % | ×1.12 | 46 % | 0.95 |
| R12 head, FOV 60 | 512 | 0.645 | 0.222 | 54 % | ×1.12 | 47 % | 0.97 |
| R12 interim (histogram only), FOV 65 | 384 | 1.092 | 0.066 | 65 % | ×1.28 | 70 % | 1.19 |
| R12 interim (histogram only), FOV 65 | 512 | 1.047 | 0.067 | 71 % | ×1.39 | 72 % | 1.18 |
| R12 interim, FOV 60 | 384 | 1.166 | 0.072 | 64 % | ×1.38 | 70 % | 1.20 |
| R12 interim, FOV 60 | 512 | 1.162 | 0.075 | 78 % | ×1.48 | 72 % | 1.20 |
| R12 head FOV 60, no pair term | 384 | 0.578 | 0.210 | 44 % | ×1.09 | 48 % | 0.94 |
| R12 head FOV 60, no pair term | 512 | 0.619 | 0.208 | 49 % | ×1.19 | 50 % | 0.97 |
| R12 head FOV 60, no anime | 384 | 0.638 | 0.215 | 51 % | ×1.14 | 47 % | 0.97 |
| R12 head FOV 60, no anime | 512 | 0.646 | 0.224 | 58 % | ×1.09 | 44 % | 0.99 |
| DA3-Metric-L true focal | – | 0.533 | 0.230 | 37 % | ×0.86 | 48 % | 0.87 |
| DA3-Metric-L 65° guess | – | 0.470 | 0.266 | 36 % | ×0.82 | 37 % | 0.90 |
| DA2-Metric-L auto | – | 0.553 | 0.185 | 41 % | ×0.86 | 50 % | 0.91 |

## Stability (app's 1 s range smoothing, 24 maps/s; jitter %/frame, drift % over 4 s)

| clip | model | median m | jitter median | drift median | jitter nearest | drift nearest |
|---|---|---|---|---|---|---|
| palworld | R11 (shipped round 11) 384 | 2.19 | 1.38 | 6.8 | 2.00 | 7.5 |
| palworld | R11 (shipped round 11) 512 | 2.19 | 1.29 | 9.0 | 2.23 | 8.1 |
| palworld | R12 head, FOV 65 (shipped) 384 | 1.81 | 0.51 | 6.4 | 1.34 | 5.6 |
| palworld | R12 head, FOV 65 (shipped) 512 | 1.80 | 0.69 | 9.0 | 1.41 | 6.1 |
| palworld | R12 head, FOV 60 384 | 1.90 | 0.55 | 7.7 | 1.24 | 6.1 |
| palworld | R12 head, FOV 60 512 | 1.91 | 0.66 | 10.7 | 1.41 | 7.9 |
| palworld | R12 head FOV 60, no pair term 384 | 2.09 | 0.90 | 8.4 | 1.95 | 5.1 |
| palworld | R12 head FOV 60, no pair term 512 | 2.11 | 1.05 | 9.5 | 2.06 | 5.6 |
| tos_in | R11 (shipped round 11) 384 | 2.88 | 1.88 | 18.3 | 3.67 | 11.8 |
| tos_in | R11 (shipped round 11) 512 | 3.20 | 2.26 | 25.3 | 2.55 | 17.4 |
| tos_in | R12 head, FOV 65 (shipped) 384 | 1.58 | 0.92 | 6.3 | 2.79 | 5.7 |
| tos_in | R12 head, FOV 65 (shipped) 512 | 1.76 | 0.75 | 8.1 | 1.63 | 4.7 |
| tos_in | R12 head, FOV 60 384 | 1.78 | 0.99 | 3.9 | 3.05 | 11.2 |
| tos_in | R12 head, FOV 60 512 | 1.97 | 0.82 | 5.7 | 1.63 | 4.7 |
| tos_in | R12 head FOV 60, no pair term 384 | 1.79 | 1.39 | 10.8 | 3.98 | 9.5 |
| tos_in | R12 head FOV 60, no pair term 512 | 1.88 | 1.13 | 10.3 | 1.98 | 5.9 |
| tos_out | R11 (shipped round 11) 384 | 4.65 | 0.44 | 9.2 | 0.49 | 2.3 |
| tos_out | R11 (shipped round 11) 512 | 4.10 | 0.42 | 6.7 | 0.51 | 2.8 |
| tos_out | R12 head, FOV 65 (shipped) 384 | 7.02 | 0.88 | 7.6 | 0.51 | 1.4 |
| tos_out | R12 head, FOV 65 (shipped) 512 | 6.33 | 0.67 | 3.9 | 0.57 | 1.7 |
| tos_out | R12 head, FOV 60 384 | 7.78 | 0.80 | 7.6 | 0.46 | 1.3 |
| tos_out | R12 head, FOV 60 512 | 6.17 | 0.61 | 4.9 | 0.58 | 2.3 |
| tos_out | R12 head FOV 60, no pair term 384 | 7.79 | 0.90 | 7.7 | 0.49 | 1.8 |
| tos_out | R12 head FOV 60, no pair term 512 | 7.15 | 0.68 | 4.6 | 0.56 | 1.6 |
| st_alley | R11 (shipped round 11) 384 | 1.60 | 0.39 | 9.1 | 0.91 | 3.0 |
| st_alley | R11 (shipped round 11) 512 | 1.45 | 0.60 | 11.7 | 0.57 | 2.8 |
| st_alley | R12 head, FOV 65 (shipped) 384 | 2.25 | 0.65 | 7.5 | 1.38 | 6.1 |
| st_alley | R12 head, FOV 65 (shipped) 512 | 2.47 | 0.84 | 5.8 | 0.78 | 10.4 |
| st_alley | R12 head, FOV 60 384 | 2.44 | 0.68 | 7.7 | 1.34 | 6.5 |
| st_alley | R12 head, FOV 60 512 | 3.15 | 0.98 | 6.2 | 0.84 | 14.5 |
| st_alley | R12 head FOV 60, no pair term 384 | 2.58 | 0.80 | 7.5 | 1.46 | 6.6 |
| st_alley | R12 head FOV 60, no pair term 512 | 2.82 | 0.98 | 6.5 | 0.93 | 9.0 |

Sintel sequences with GT (raw per map): scale jitter %/frame, drift %, nearest jitter

| model | jitter | drift | nearest jitter |
|---|---|---|---|
| r11_384 | 9.74 | 24.2 | 5.95 |
| h60_384 | 4.24 | 19.3 | 3.94 |
| h65_384 | 4.83 | 19.7 | 4.73 |
| h60np_384 | 5.17 | 19.3 | 4.88 |
| r11_512 | 9.59 | 21.9 | 6.38 |
| h60_512 | 4.88 | 22.6 | 4.05 |
| h65_512 | 4.86 | 18.0 | 4.32 |
| h60np_512 | 4.88 | 18.5 | 3.80 |
| da3m | 3.11 | 12.9 | 3.85 |
| da3m_guess | 3.11 | 12.9 | 3.85 |

## Cost

- Export: + 2 MEAN reductions and a concatenation, +424 bytes; the map is unchanged (corr 1.000000 to torch).
- C head per map: 20 µs desktop (R11 net 2 µs; the features it shares with R11 ~1 ms). Quest estimate: < 0.1 ms CPU, MEANs < 0.05 ms GPU.

# Round 12 test 2: ZipDepth fine-tuned for anime, burned in subtitles masked vs taught in front

`finetune_zip.py` (fused ZipDepth, all weights, batch norms on running statistics), teacher Depth Anything V2 Large
relative (`teach_da2rel.py`, 518, stored at short side 224) over 61 anime episodes (owner's files, dense frames) + 19
COCO packs (30 % of each batch), held out: 7 episodes + 1 COCO pack. SSI L1 + gradient term, 384 crops, AdamW 2e-5
one cycle, 12000 steps of 16, `--keep 1` = the photo crops also held to the shipped model's map (without it, run 1,
photos stayed 10-17 % worse at every eval and the run was stopped at 11600 steps). `wise_ft.py` swept weight space
blends with the shipped model; a = 1 stayed the best (mask) or equal with more text in front (front).

Trainer's held out eval (SSI-MAE vs DA2-L, 280 anime frames / 120 photos, subtitle boxes left out of the error):

| | anime | photos | subtitle front share | subtitle spread |
|---|---|---|---|---|
| shipped ZipDepth | 0.1004 | 0.0511 | 0.27 | 0.143 |
| `--subs mask` (run 3) | 0.0787 | 0.0519 (+1.5 %) | 0.25 | 0.169 |
| `--subs front` (run 2) | 0.0808 | 0.0523 (+2.3 %) | 0.60 | 0.153 |

Exported tflites (LiteRT CPU, the app's input sizing, 384 short side) on the earlier anime test set and 168 frames
of the held out episodes (`tflite_maps.py`; front share = text pixels nearer than the scene's 90th percentile):

| SSI-MAE vs DA2-L | ZipDepth | Anime (mask) | Anime (front) |
|---|---|---|---|
| held out episodes (168) | 0.1089 | 0.0901 | 0.0931 |
| Morevna (12) | 0.0822 | 0.0704 | 0.0723 |
| Pepper&Carrot (13) | 0.1306 | 0.1166 | 0.1130 |
| Sintel/BBB CGI (7) | 0.0710 | 0.0692 | 0.0777 |
| COCO photos (12) | 0.0528 | 0.0526 | 0.0525 |
| held delta1 / edge / wobble | 0.565 / 0.53 / 0.45 | 0.627 / 0.68 / 0.43 | 0.616 / 0.66 / 0.51 |
| subtitle front share (99 frames) | 0.24 | 0.24 | 0.61 |

Learned (R12) range on the anime weights (its head reads the export's picture summary, which the fine-tune moves):
nearest metres change a median 19 % (mask) / 18 % (front) per picture against ZipDepth on the same frames, no
systematic bias (median ratio 0.97 / 1.03). Export size and graph unchanged (12411444 bytes each, corr 1.000000).
