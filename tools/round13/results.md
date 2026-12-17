# Round 13: the diorama's pulse with every depth map

> Round 15 found the cause on the headset (tools/round15/results.md). This round was right that frames come late behind the model, wrong about the remedy (GL context priority does not reach the model's OpenCL work) and about what is seen.

Owner (Quest 3, round12-test2): in the Diorama the picture pulses out and back once per depth update, also on a
frozen frame and with every filter off; the Screen view does not.

## Data path: ruled out (pulse.c, the app's own C)

`pulse.c` replays nativeUploadDepth (still blend + freeze, Steady, range mode + range lock, rangeApply, 8 bit) and the
frame loop's diorama bookkeeping (slot taken, mesh ramp, range in force, perspective, Abstand hold) per 90 Hz refresh
with xr_depthmap.c / xr_steady.c / xr_depthrange.c / xr_diorama.c, defaults (perspective, Learned, distance 1 m),
20 maps/s, 60 fps video, maps published 45 ms after capture. Room scene, 384 ZipDepth CPU maps
(E:/dev/iw3lab-data/round11/still384).

| input | settings | wobble mm | step mm | out-and-back per cycle mm |
|---|---|---|---|---|
| identical frame | defaults (freeze holds the map) | 0.000 | 0.000 | 0.000 |
| identical frame | all filters off (120 maps published) | 0.000 | 0.000 | 0.000 |
| identical frame | relief / 5 maps/s / 30 maps/s at 72 Hz | 0.000 | 0.000 | 0.000 |
| JPEG-noisy copies | defaults | 4.7 | 1.27 | 0.019 |
| JPEG-noisy copies | filters off | 14.3 | 9.99 | 0.016 |

On an identical frame nothing the diorama draws changes between maps (with the defaults the map is not even published
after 1 s), so a pulse that stays on a frozen frame with every setting cannot come from maps, ranges, filters, ramp,
anchor or distance hold. Noisy input gives random steps, not an out-and-back move (< 0.1 mm).

## Cause: frame pacing on the GPU

What still happens every depth cycle on a frozen frame: the capture, a ZipDepth run (~18 ms on the Quest 3 GPU at
384), the stage's upload. All contexts were created at the default priority, and Adreno only switches between
contexts of one priority at command buffer ends (Meta: preemption only between dispatches/bins), so a frame submitted
while the model runs waits for it and misses the display; a new map's first frame also waited on the GPU
(`glWaitSync`, waitForDepthSlot) for an upload queued in another context. The Screen view is a quad/cylinder layer
the compositor places itself every refresh, so a late frame only shows an older picture in the right place. The
diorama is a projection layer: a refresh without a new frame shows the last one re-projected by TimeWarp, which
without app depth corrects head ROTATION only (Meta, App SpaceWarp doc), so the whole scene moves with the head's
translation for those refreshes and snaps back with the next frame: a pulse per map.

`pacing.py` (a MODEL, not a measurement): 90 Hz, frame 5 ms GPU, ZipDepth 18 ms, head sway 6 cm/s, point at 1 m.

| model buffers per run | slack | stale refreshes/s Off | Off but no upload wait | Frame first |
|---|---|---|---|---|
| 1 | 2 ms | 50 | 50 | 0 |
| 4 | 2 ms | 20 | 20 | 0 |
| 16 | 2 ms | 0 | 0 | 0 |
| 1 | 4 ms | 40 | 40 | 0 |
| 4 | 4 ms | 5 | 5 | 0 |

Off shows a 1-2 px out-and-back per depth cycle at 6 cm/s of head motion; how much depends on how the delegate splits
its run, which only the headset shows. The upload wait adds nothing at 20 maps/s (the GPU is idle when the upload
lands) but makes every adopting frame wait once a run is under way at higher rates.

## Fix (2d setting GPU priority, default Frame first)

- Frame loop context `EGL_CONTEXT_PRIORITY_HIGH_IMG` (granted level logged and in the stats), so frames preempt a model
  run between dispatches.
- Each depth model size's thread gets a LOW priority context of its own (ShapedModelPool.ThreadHook,
  nativeBindModelGl); the GPU delegate on OpenGL runs in the context current on its thread
  (tflite gl/egl_environment.cc). The old single size route's depth context is LOW too.
- A staged map is taken only once its upload fence has signalled (`depthSlotReady`, glGetSynciv, no wait), asked
  again next refresh otherwise.
- Stats line `Pacing:` = refreshes missed, those within 80 ms of a capture, maps taken, frames that waited for an
  upload, priorities granted. Debug page: `adb logcat -s VrApi` (Stale = refreshes shown with an old frame).
- Model low = only the model's contexts low + wait-free adoption; Off = round 12, for the A/B.

Picture: `pulse_before_after.png` (scratch round13): panel 1 real replay, panels 2-3 the model.
