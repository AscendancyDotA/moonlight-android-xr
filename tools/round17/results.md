# Round 17 (round12-test7): the diorama's per-eye quads – resolution vs. the far plane, eye dropouts, late refits

Owner on round12-test6 (verbatim): „the quads for eyes are messed up. when moving in a certain way sometimes an eye
stops rendering. when changing resolutions etc they also dont update or update way later idk what the trigger is but
this doesnt matter really its just a hint, now the real issue, the further the back plane from the front plane the
lower resolution the front plane will get, so its not rendering at full resolution at all.“

His settings (shared_prefs read over adb before he asked to be left alone, 17.12. 16:24): perspective 100 %,
Far:near 5.5, anchor Camera, size plane Auto, plane 100 %, fov 60, Abstand 0 m, true size 100 % (log: 1.96 m wide),
stream 2560x1440, diorama resolution 100 %, eye buffers „Recommended“, 72 Hz. **No measurement on the headset this
round** (owner's request): every number below is from the app's own C functions on the desktop.

## 1. Resolution falls with the far plane – cause found in the code, fixed

`renderDiorama` (round 15/16) fitted each eye's view round a box `modelWide` = the model matrix with its x and y
axes scaled by `backScale` (the perspective's far face width), at **both** ends `zBack..zFront`. The box drawn is a
frustum: the far face is backScale wide, the nearest face frontScale (`dioramaFrustumLines`). So the nearest face
counted backScale times too wide, the tight view grew with it (up to the held frame's limit of ±1.2 rad), and the
picture's pixels per tangent (`streamW / objTanW`, objTanW = that view) fell as 1/backScale. The nearest face – the
stream's whole width – got a third of its pixels at Far:near 5.5.

Fix: `DioramaBox` (zBack, backScale, zFront, frontScale) and `dioramaBoxCorner`; the tight view, the plane, the
spread and the facing probe use the frustum (`dioramaTightFovBox`, `dioramaBoxPlaneBox`, `dioramaBoxSpreadBox`);
the pixels come from the nearest face's own angular width (`dioramaPictureTanW`), not from the whole box's view.

`tools/round17/quadres.c` (the app's functions, his geometry, left eye, held frame; Quest 3 view assumed
-52/+44/+46/-52 deg – it only moves the 2x display cap). Nearest face, px across of the 2560 stream / px per degree
in the middle (display itself: 13.1 px/deg at 1680 eye buffers, 16.0 at Panel 1:1 2064):

| Far:near | test6, 1680 | test7, 1680 | test6, 2064 | test7, 2064 |
|---|---|---|---|---|
| 1.05 | 1728 / 26.1 | 1727 / 26.1 | 2122 / 32.1 | 2123 / 32.1 |
| 2 | 1207 / 18.3 | 1728 / 26.1 | 1207 / 18.3 | 2123 / 32.1 |
| 3 | 805 / 12.2 | 1728 / 26.1 | 805 / 12.2 | 2122 / 32.1 |
| 4 | 604 / 9.1 | 1728 / 26.1 | 604 / 9.1 | 2123 / 32.1 |
| **5.5 (his)** | **575 / 8.7** | **1728 / 26.1** | **575 / 8.7** | **2123 / 32.1** |
| 8 | 575 / 8.7 | 1728 / 26.1 | 575 / 8.7 | 2123 / 32.1 |

(Abstand 0, camera at the eyes. With Abstand 1 m: test6 439 px at 5.5, test7 1088 px, the cap.) test6 at his
settings drew the nearest face at 8.7 px/deg, below the panel's own ~13–16: visibly soft. test7 stays at the
2x-display cap for every Far:near. The relief (no perspective, backScale 1) is unchanged bit for bit (host test).
Cost: the held view is now ~1.24 tangents instead of up to 5.14 per eye at the same or smaller rectangle, so the
GPU draws no more pixels than before (at 5.5: 1728 px across a 1.24-tangent view vs 2560 clamped across 5.14).

## 2. „Changing resolutions … update way later“ – fixed

The held rectangle (`heldW/H`) and the quad's plane were only worked out again when the held view stopped fitting
the box (eyes moved several cm / the box changed shape) or the swapchain was smaller. A new stream size, diorama
resolution or eye buffer size therefore waited for the next refit. Now the size is worked out every picture from
the held view and taken over at once when it differs by more than 4 % (`dioramaHeldSizeHolds`, a sway does not
resize it); the plane follows the box when it moves by more than 10 % (`dioramaPlaneHolds`).

## 3. „An eye stops rendering when moving in a certain way“ – two causes found in the arithmetic, NOT proven on the headset

- A box whose nearest corner is centimetres from the eyes (Abstand 0 with the relief; any box leant into) passed
  the old test (corner > 1 mm in front of each eye) and hung each eye's quad at 2·near·far/(near+far) – a few cm in
  front of that eye, about 2·near. A quad that close is likely inside the compositor's near clip, and a lean of a
  few cm puts it behind the eye: that eye shows nothing while the other (a little farther back with the head turned)
  still does. Now `dioramaQuadClear`: quads only while each quad's plane is ≥ 0.25 m from its eye and the eye stands
  ≥ half of that in front of it; otherwise the layer is a projection (both eyes) as before round 15.
- With the old box at his settings each eye's quad was clamped to the held frame's limit: ±1.2 rad, a quad ~137°
  wide (14.7 m at 2.9 m). Whether Quest's compositor culls such a quad per eye is not known; test7's quads are
  ~63° wide.

Headset check for this: the pacing line in moonlight.log every 10 s now says `N pictures as quads, K switches
between quads and a projection; nearest face P px across of a W px stream (S %)`. A dropout with `switches 0` and all
pictures as quads would rule both out.

## Host tests

`test_diorama.c`: `testFrustumBox` (faces of a frustum from its apex take the same angle for far:near 1..8; the
nearest face's pixels do not depend on the far plane; the old widened box gives < half from 3x; the cuboid path is
identical to round 16's; every frustum corner inside its tight view from aside), `testQuadGuards` (quad clear /
behind / centimetres off the eye; held size 2 % kept, stream size or 10 % resolution step taken anew; plane hold).
xr_diorama: 407983 checks, 0 failed.
