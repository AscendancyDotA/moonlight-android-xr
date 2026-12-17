# Round 14: the diorama's pulse with every depth map, again

> Round 15 found the cause on the headset (tools/round15/results.md): late frames behind the depth model's OpenCL work, which the compositor shows on a projection layer as a 0.8 px stretch. The reasoning below that late frames cannot be seen with the head still is wrong.

Owner (Quest 3, round12-test3): nothing changed. His words: a still frame in the Diorama still pulses with every
depth update, "into some direction and back, like a heartbeat"; the Screen 3D shows none of it; he ran with the
filters off and is not sure they do much.

## What round 13 got wrong

Round 13 replayed an *identical* frame, got 0.000 mm and concluded timing (frames late behind the model on the GPU,
TimeWarp turning but not moving a repeated projection layer). By the arithmetic that cannot be what he sees
(reasoned, not measured on a headset):

- a repeated frame is re-shown turned for the head; with the head still it is the same picture. A sway of 1 cm/s over
  one repeated 90 Hz frame is 0.1 mm at 1 m, 0.15 px on a Quest 3. Late frames only show when the head moves fast.
- the GPU delegate most likely runs on OpenCL on the Quest (its default where there is one; not read from a
  headset log), which the low priority GL context does not reach.

The audit this round found no state the frame loop draws from that changes with a map except the map and its range
(`xr_gl.c` renderVideoFrame/runUpsample, `xr_diorama_gl.c`, the capture in `xr_depth.c`): GL state is set per pass,
slots rotate over four textures with the reader one behind, the range/map mismatch between upload and adoption
moves under 0.3 mm in the replay (`--fix slot`, also with a 10 fps picture). So with identical maps nothing can
pulse; what pulses is the maps differing, which the replay shows as soon as the frame has any noise.

## What the lab can and cannot say (pulse14.c)

`pulse14.c` = round 13's replay (the app's own C) plus the gauge step, the range's time constant, and what a viewer
at the default place (1.5 m wide picture 1.5 m away, start held at 1 m, perspective, Learned) sees move with each
map, in Quest 3 pixels (25 a degree): all of it / the part the whole picture makes together (a shift and a zoom
fitted over the vertices) / the rest per vertex. Stills = 30 JPEG-noisy copies of one frame through ZipDepth 384 on
the CPU (E:/dev/iw3lab-data/round11/still384), 20 maps/s; clips = round 11's moving clips.

| clip | settings | gauge 0: all / whole / vertex px | gauge 100 |
|---|---|---|---|
| room still | defaults | 0.19 / 0.08 / 0.18 | 0.15 / 0.06 / 0.14 |
| room still | every filter off | 1.39 / 0.69 / 1.20 | 1.24 / 0.61 / 1.08 |
| room still | filters off, range time 0 | 1.62 / 1.05 / 1.23 | 1.24 / 0.61 / 1.08 |
| room still | filters off, relief | 2.67 / 1.34 / 2.31 | 2.13 / 0.91 / 1.92 |
| landscape still | defaults | 0.30 / 0.10 / 0.28 | 0.28 / 0.10 / 0.27 |
| landscape still | every filter off | 2.20 / 0.84 / 2.04 | 2.01 / 0.64 / 1.91 |
| landscape still | filters off, range time 0 | 2.53 / 1.31 / 2.16 | 2.01 / 0.64 / 1.91 |
| desktop still | every filter off | 0.55 / 0.27 / 0.48 | 0.52 / 0.22 / 0.48 |
| move clip | defaults | 1.20 / 0.52 / 1.08 | 1.13 / 0.42 / 1.05 |
| move clip | every filter off | 2.95 / 1.64 / 2.45 | 2.75 / 1.23 / 2.46 |
| pan clip | defaults | 0.93 / 0.27 / 0.88 | 0.84 / 0.17 / 0.82 |
| pan clip | every filter off | 1.73 / 0.85 / 1.51 | 1.51 / 0.47 / 1.43 |
| identical frame | any | 0 | 0 |

Read honestly:

- With the defaults the lab's still moves 0.2-0.3 px a map: not a heartbeat. With every filter off it moves
  1.4-2.7 px a map, a third to a half of it the whole picture together. That is the owner's test condition, and
  it is the model's output differing from map to map, not the drawing.
- The gauge step takes 10-45 % off the whole-picture part and never adds (cost 0.2-0.5 ms a map on the desktop).
  It is an improvement, not a cure: most of what moves in these clips is per texel.
- The lab's maps are CPU maps of JPEG noise with the histogram-only range head (the clips carry no picture
  summary). What the Quest's GPU maps and the summary head do on his stream is not known here. A heartbeat much
  larger than these numbers would mean the headset's maps or its learned range move far more than the lab's.

## What ships

1. **Gauge lock** (Steady page, default 100 %): `depthGaugeStep` (xr_depthmap.c). ZipDepth's map is only defined
   up to a scale and a shift, and both wobble per run; each new map is put on the scale and shift of the one before
   by a robust reduced-major-axis fit over ~24k texels (two reweighted passes, texels that really changed weighted
   down), trusted by how alike the maps are (0.85..0.97 correlation), leaking back to the model's own gauge over
   4 s. Nothing is averaged over time. While maps are the same scene the range follows no faster than 1 s.
2. **Pulse test** (Steady page, never stored): Hold all / Model paused / Hold range / Hold map. One pass on the
   headset says which part a pulse comes from: still there with everything held = not the depth data at all.
3. **Pulse meter** (stats, and the log every 10 s): per map how far the drawn map, the gauge, the range's ends, the
   learned shift and distance and the model's input moved.

Run: `tools/round14/lab.sh <pulse14.exe> [still dir]`; build line in the script's head.
