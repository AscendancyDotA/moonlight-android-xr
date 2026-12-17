# Round 15: the diorama's pulse, found on the headset

Owner (Quest 3, round12-test4): the heartbeat is exactly the same in every Pulse test step, "Hold all" and "Model
paused" too, so it is not the depth data, the range or the gauge; and, wearing it: "it's 100% the Diorama box
drawing". He was right. Everything below was measured on his headset over adb (Wi-Fi), on his own session: 120 Hz
for a 60 fps stream, ZipDepth Anime (subtitles in front) at 896x512 on the GPU, depth fixed at 1 map a second,
Diorama with perspective, a still desktop as the picture, the headset on his head.

## The cause, in two parts

1. **A frame that comes late makes the headset's compositor show the diorama's layer about 0.8 px off at one side
   of the picture.** The diorama went up as a projection layer (a picture drawn for a pose and a field of view).
   Whenever the compositor has to show a frame again because the next one is late, it shows that layer stretched:
   next to nothing at the picture's left, 0.7 to 0.85 px at its right, for as long as the frame is late, and back
   with the next fresh frame. The stats panel, the bar and the room in the same recording do not move (0.00 px).
   Why the compositor does that I do not know; it is not in anything the app hands it.
2. **Frames came late with every run of the depth model.** LiteRT's GPU delegate runs the model on OpenCL
   (read from the headset: "Initialized OpenCL-based API", `libOpenCL_adreno.so` in the process's maps). Its work
   sat on the GPU ahead of the frame loop's: once a map the frame thread was held 29 to 38 ms in `xrBeginFrame`
   (perfetto), VrApi counted 11 to 14 stale frames a second in runs of 8 to 17. Round 13's priorities were set on
   OpenGL contexts, which carry none of the model's work, so they changed nothing.

Together: with every depth map (once a second at his setting) the picture's one side went out by a pixel and
back, twice within a fifth of a second. That is the heartbeat. The Screen view never showed it because its layers
are quads, which the compositor places in the room itself every refresh.

## How it was pinned down

`stretch.py` counts the pulse in a screen recording by its own mark: the shift of a cell at the picture's right
against the frame before, less that of a cell at its left. A move of the head shifts both alike and does not
count. All recordings 20 s unless said, `ab.sh` for each.

| what | stale frames a second, longest run (VrApi) | pulses |
|---|---|---|
| projection, model's OpenCL priority not asked (round12-test4) | 13.8, 14 | 41 (82 edges), 0.70 to 0.84 px |
| **quads**, priority not asked | 11.0, 12 | **0** |
| projection, **OpenCL low** | 2.3, 6 | 37, shorter (10 to 70 ms) |
| **quads, OpenCL low (shipped)** | 0.9, 3 | **0** |

What rules the app's own drawing out, and late frames in:

- One picture drawn once and handed in again from then on (`debug.moonlight.diothin 2`), 10 s: still 7 pulses,
  each one frame long, with VrApi at 0.9 stale frames a second. Nothing is drawn, so nothing drawn can pulse.
- The upsampled depth kept as it is (`upsamplefreeze 1`), no third picture inside 1.7 refreshes (`diothin 1`), the
  layer's frame held or taken anew every picture (`diolayer 1..4`): the pulse stays in all of them.
- **Frames made late on purpose** (`debug.moonlight.diostall 40`: every thirtieth diorama frame sleeps 40 ms), 10 s:
  as a projection 32 pulses, 0.35 s apart, 40 ms long: the stall's own beat and length. As quads: 0.
- A log of everything the diorama is drawn from (`diolog 1`, 47 values a frame): nothing changes between maps, the
  eye moves about 0.01 mm a frame (the head was still), and about once a second a frame arrives 44 ms after the
  one before it.
- Quads against the projection in one recording (`diolayer 0 -> 4 -> 0` with the model paused): no step in the
  picture at either switch, so the quads show the same picture in the same place.

## The fix

- **The diorama's layer is a quad an eye** (`dioramaBoxPlane`, `dioramaQuadFor` in xr_diorama.c, `addDioramaLayer`
  in xr_layers.c): each eye's picture hung in the room where the box is, sized to fill exactly the field of view
  it was drawn with. The frame the picture is drawn in is held (it looks from each eye at the box's centre and
  keeps its field of view while the box fits), so the quad hangs still. One layer more than before, still one
  fewer than the Screen view's three. A corner of the box behind an eye, or Resolution at 0, falls back to the
  projection.
- **The depth model's OpenCL context is asked for at low priority** (`app/src/main/jni/cl-priority`, Qualcomm's
  `cl_qcom_priority_hint`). LiteRT makes that context itself with no option for it, and opens `libOpenCL.so` by
  name, so the app ships a small library of that name that hands every call on to the system's (112 functions on
  the Quest 3) and adds the hint in `clCreateContext`. It follows the existing GPU priority setting: Frame first
  and Model low ask for low, Off asks for nothing. Logcat `xr-cl` says what came of it, the Pacing stats line too.

OpenCL priority alone, four fresh sessions in turn (quads, 21 s of VrApi each, and the app's own count):

| model's OpenCL priority | frames a second | stale a second | longest stale run | refreshes missed in 10 s |
|---|---|---|---|---|
| not asked | 113.1, 112.8 of 120 | 11.1, 12.5 | 12, 17 | 73 to 81 of 1200 |
| low | 120.4, 120.3 of 120 | 0.9, 0.9 | 2, 2 | 0 of 1200 |

With the depth rate set to 10 and 30 a second (`debug.moonlight.depthrate`): not asked, the display stepped down
from 120 over 90 to 72 Hz and still showed 68 of 72 with 5 to 13 stale a second; low, it stayed at 120 Hz with
120.4 of 120 and 0.8 to 1.4 stale.

**What low priority costs:** the model gets the GPU time the frames leave. At 896x512 with the display at 120 Hz
(GPU 98 % busy) one run took 135 ms instead of 38 ms, the depth was 294 ms old instead of 97 ms, and it reached
7.2 maps a second instead of 10.2 (the stream delivered about 10 frames a second at the time; the 38 ms run had
the display at 72 Hz). At his 1 map a second that does not matter; for fast depth on a busy GPU it does, and GPU
priority Off gives the old split back. With the quads the pulse is gone either way.

## Corrections to earlier rounds

- Round 13 was right that frames come late behind the model and wrong about the remedy (GL context priority does
  not reach OpenCL) and about what is seen (not TimeWarp carrying the picture with the head: the head was still).
- Round 14's "late frames cannot be seen with the head still" was reasoning and is wrong: they are seen, as the
  compositor's 0.8 px. Its gauge lock, pulse test and pulse meter stay; they were never the heartbeat's cure.

## Not known, not checked

- Why the compositor shows a re-shown projection layer differently, and whether other headsets do.
- The owner's own eyes on the fix: the recordings are the left eye's picture as the compositor made it.
- Fast head moves with the quads. A quad stays in the room while a frame is late, where a projection turned with
  the head; with fresh frames the two are the same picture.
- The controller models are still a projection layer and will show the same 0.8 px on a late frame.

## Tools

`measure.sh`, `ab.sh`, `stretch.py` (above); `pulses.py`, `eventgrid.py`, `pulseshot.py`, `diffenergy.py`,
`pulse_video.py` (earlier looks at the same recordings: level steps, per cell shifts, a magnified picture of one
pulse); `offcpu.py` (where the frame thread sleeps, from a perfetto trace); `gen_cl_forward.py` (writes
cl-priority's `cl_forward.S` and `cl_names.h` from the list of OpenCL names the delegate asks for).
