# Round 16: "60 picked, 120 Hz forced", the slow depth model, the keyboard's pointers, the debug build

Owner (Quest 3, round12-test5, heartbeat gone): (1) with the model at low GPU priority a depth map takes 150 ms in
the void and 300 ms in passthrough instead of 50; (2) he picks 60 in the app and the headset runs at 120 Hz, which
he felt was new; (3) the two pointers on the keyboard are gone, and come back with the stats off. Asked on top:
whether the debug builds handed out are compiled without optimisation. The GPU priority default stays as test 5
shipped it (his word: it fixes the lag at 99 % GPU). All measured on his headset over adb, his session: 60 fps
stream, Diorama, ZipDepth Anime (subtitles in front) at 896x512, depth fixed at 30 maps a second, GPU priority
"Model low", passthrough, a desktop he was working on as the picture (about 10 to 12 new frames a second).

## 1 and 2 are one thing: the diorama was drawn 120 times a second

**No refresh rate choice is lost, and nothing regressed in rounds 12c to 12e.** What he picks is the *video frame
rate* (`list_fps`), 60. A Quest 3 has no 60 Hz mode:

- the runtime lists 72, 80, 90 and 120 Hz (`display rates offered: 72 80 90 120 Hz`, every session in the log);
- asked for 60 Hz all the same (`debug.moonlight.refresh 60`, new: an unlisted rate is asked for once), it said
  `-1000101000`, XR_ERROR_DISPLAY_REFRESH_RATE_UNSUPPORTED_FB;
- `adb shell setprop debug.oculus.refreshRate 60` changed nothing (VrApi stayed at FPS=120/120);
- Meta's table of rates has "-" for 60 Hz on Quest 3 (developers.meta.com, mobile-display-refresh-rate).

So `FPS=…/60` cannot be had on this headset. For a rate the display does not have, the app takes the lowest whole
multiple (`rateForStream`, upstream since 2026-10-02): 120 Hz for 60 fps, each frame shown twice. His log shows
when it began: every session up to 17.12. 02:47 ran a 72 fps stream at 72 Hz; from 03:15 the stream is 60 fps and
every session asks for 120 Hz. Until test 5 it often did not stay there: frames were missed behind the depth
model, so the frame budget stepped the display down (his session of 04:00:09: `stepping down to 90 Hz` at
04:00:18, `to 72 Hz` at 04:00:26; again at 04:13 and 10:29, and nine later 3D switches went straight to `72 Hz
... held there while the 3D is on`). Test 5 took the missed frames away, so 120 Hz now holds. That is what felt
like a regression.

**What 120 Hz cost was the diorama.** Its picture was drawn for every refresh, 120 times a second, and the model at
low priority got what was left of the GPU:

| passthrough, test 5 build | frames shown | GPU | model run | maps a second |
|---|---|---|---|---|
| 120 Hz (automatic) | 120.1 of 120 | 99 % | 381 ms | 2.6 |
| 90 Hz (`debug.moonlight.refresh`) | 90.7 of 90 | 98 % | 102 ms | 9.7 |
| 80 Hz | 80.7 of 80 | 96 % | 86 ms | 11.4 |
| 72 Hz | 72.8 of 72 | 96 % | 82 ms | 12.1 |
| 120 Hz, the diorama drawn once and never again (`diothin 2`) | 120.4 of 120 | 67 % | 48 ms | 12.2 |

(The picture changed about 10 to 12 times a second, and a map is only made of a new frame: 12 a second is all
there was to make, whatever the rate asked for.)

**Fix: the last picture once more while the head rests** (`dioramaShowAgain`, `dioramaBoxSpread`,
`dioramaAgainError` in xr_diorama.c; the decision in `renderDiorama`). Since test 5 the diorama's layer is a quad
the compositor places in the room itself every refresh, so a picture need not be drawn for a refresh to stand
still. The picture of the refresh before is shown once more when nothing it was drawn from has changed (a hash of
all of it but the eyes' places; the stream's picture and the depth map only change in a frame that draws them
anew) and the eyes have moved so little since that no point of the box would be more than a quarter of a pixel
from where a new picture would put it. Never twice running: at least every second refresh has its own picture. A
head that moves gets a picture every refresh as before.

One session, switched live (`debug.moonlight.diorate`, `debug.moonlight.refresh`), passthrough, the owner at his
desk with the headset on:

| display | diorama | frames shown | stale a second | GPU | model run | diorama pictures in 10 s |
|---|---|---|---|---|---|---|
| 120 Hz (automatic) | a picture every refresh (test 5) | 120.5 of 120 | 1.5 | 99 % | 353 ms | 1200 |
| 120 Hz (automatic) | **as shipped** | 120.6 of 120 | 0.1 | 89 % | **76 ms** (71 to 96 over five runs) | 630 to 690 |
| 90 Hz | a picture every refresh | 90.5 of 90 | 0.3 | 98 % | 105 ms | 900 |
| 90 Hz | as shipped | 90.6 of 90 | 0.1 | 75 % | 55 ms | 475 to 590 |
| 72 Hz | a picture every refresh | 72.6 of 72 | 0.1 | 83 % | 66 ms | 720 |
| 72 Hz | as shipped | 72.5 of 72 | 0.1 | 67 % | **47 ms** | 425 to 455 |

In the void at 120 Hz (an earlier build of the round, the rule then tied to the stream's rate, the same on a
120 Hz display): 64 ms against 132 ms with a picture every refresh.

The automatic rate stays 120 Hz for a 60 fps stream: each frame twice, no judder, and the model at 71 to 96 ms
instead of 353 to 381. 72 Hz is quicker still for the model (47 ms, about what he had before test 5), at the price
of 60 fps on 72 Hz: 12 refreshes a second repeat a frame, which can show as judder in pans (arithmetic, not
looked at). A step down by the frame budget no longer costs the model anything.

While the every refresh variant ran at 120 Hz in his real use (moving the keyboard about), 32 of 241 refreshes
were missed and the frame budget stepped the display down to 90 Hz; as shipped the same minutes show 0 to 3 of
1200 missed.

The heartbeat stays away. 15 s recordings of the shipped build, `tools/round15/stretch.py --rest 0.2` (new: only
frames in which the head itself moved under 0.2 px count, which is where the pulse showed, one side still and the
other a pixel out): 0 edges over 0.5 px in two recordings (the picture moved 37 and 104 px in all), against 79
edges, 40 pulses, in test 4's 20 s recording of round 15 under the same filter. Without the filter the measure
fires whenever the head turns, in every variant and most of all with a picture every refresh (331 edges in a
recording with the picture moving 2040 px): the two sides of a picture do move apart then. So it says nothing
about a moving head, and what a moving head sees was not measured otherwise; by the rule it gets a picture every
refresh, as in test 5. A projection layer put back for 15 s in this round showed no pulse at rest either: with
the model at low priority hardly a frame is late any more.

(Commit ce9b061f gives as its reason that a recording with the head moving showed the picture's two sides
stepping apart on every second frame under the first rule. The variant with a picture every refresh shows the
same steps at the same spacing, so that reading does not hold. The head at rest rule stands on its own bound, a
quarter of a pixel, and on the numbers above, not on that recording.)

**And a display rate of his own** (2d settings, *Headset display rate*: Automatic, 72, 80, 90, 120 Hz;
`nativeSetDisplayPrefs`, `ctx->ratePref`). A rate picked is asked for as it is and never stepped down. Set to 72
on his headset (the preference written with run-as, taken out again after): `display rate: asking for 72 Hz,
picked in the settings`, VrApi FPS=72.6/72. Live from adb as before: `setprop debug.moonlight.refresh 72` (0 for
automatic). *Diorama: a picture for every refresh* (2d settings, off by default) gives test 5's drawing back.

Not measured: 60 fps video in motion (the picture was a desktop at 10 to 12 new frames a second; with a new frame
on every second refresh the diorama draws 60 pictures a second at 120 Hz, about what a resting head draws here);
test 5's "50 ms" with the priority off was not run again.

## 3: the keyboard's pointers

The frame was over the runtime's 16 layers, and the order layers are dropped in put the second hand's ray, cursor
and key ring fifth to seventh (after the toast and the pins), far ahead of the stats. The owner's own check: with
the stats off the pointers are back. On his headset the diorama, the keyboard and the settings panel on its
Diorama tab come to 9 to 11 layers (the new `layers:` log line, nobody typing); the stats (1, 3 with their handle
and pin), the second ray and cursor (2) and the two key rings (2) on top make 14 to 18, at and over the limit. The
exact frame he had was not captured. Test 4 asked him to keep the stats up for the pulse meter, and test 5's
second diorama quad added a layer; no code between test 3 and test 4 touches pointers or layers
(`git diff bda11a54 d615c56e`).

Fix (`xr_layerbudget.h`, `layerRankOf`): what shows where the hands point goes last of all. The order is now the
toast, the pins and handles, the models, the hover ring, the settings button, the clock, the glow, **the stats**,
the bar's buttons the ray is not on (new: they were never dropped, and with the ray on the bar eight of them could
leave no room), the thumbs and rings, the help, and only then the second hand's key ring, cursor and ray and the
first hand's key ring. The first hand's ray and cursor are never dropped.

- Host test (`test_layerbudget.c`, 292 checks): seven frames with the keyboard up and both hands on it (diorama's
  two quads, stats, settings panel or the bar's row, room, models, toast), 15 to 26 layers asked, 16 kept, both
  rays, both cursors and both key rings kept in every one; the stats go before any bar button; and on all eight
  tabs at their fullest with the keyboard up, with and without the help. Test 5's order on the same frame loses
  the second ray.
- On the headset (panels put up from adb with `debug.moonlight.panels`, the limit lowered with
  `debug.moonlight.maxlayers`): keyboard and settings panel up, 11 layers asked; at a limit of 8 the keyboard pin,
  the keyboard handle and the settings button went, at 5 the clock and the ring as well, nothing else. **Not seen
  on the headset: two hands on the keyboard with the stats up** - nobody was at the controllers; that is the
  owner's to confirm.

## 4: is the debug build unoptimised?

Partly, and not where it matters. From ndk-build's own command lines for the debug variant (`-B -n`):

| module | flags | |
|---|---|---|
| xr-renderer (44 files), xr-audio, cl-priority | `-O0 … -O2` | optimised: the later flag wins, set by name in their Android.mk |
| moonlight-core (35 files: the stream's receive path) | `-O0 -DLC_DEBUG` | **unoptimised** |
| depth-xnnpack (1 file of JNI glue), cpufeatures | `-O0` | unoptimised, next to no work |
| LiteRT and its GPU delegate, the OpenXR loader, opus, libcrypto | prebuilt | release builds |

Java is minified by R8 in debug too. Fixed: `-O2` by name for moonlight-core and depth-xnnpack. The difference on
the headset is small: all of the app's threads took 386 ms of CPU a second before and the receive threads a few
tens of ms of that (two unnamed threads 25 and 16 ms, audio 5, control 3; after: 20 and 8, 4, 4) - with different
pictures on the stream in the two runs, so not a clean comparison. The build stays a debug build
(`debuggable`), so `run-as` and the debug properties, which every measurement here used, keep working; what that
costs the Java side was not measured.

## Tools

`measure.sh` (VrApi and the depth stage over a stretch), `cpu.sh` (CPU by thread); the recordings with
`tools/round15/stretch.py`.
