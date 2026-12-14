# Thebes first-entry camera

The `he_03_camera_ms010` entrance sequence runs after
the skyline movie (`he104`). Its `ms010s` Matinee director owns the layer 0
fade from opacity 1 at time 0 to 0 at 2/3 second. The six-second shot also
runs the camera handoff and signals completion to the level script.

The former object-creation patch redirected `he_03_gameflow_Evt_ms010_start`
from Play (1044) to the completion event (987), even with auto-skip off.
On a fresh EGS run after a manual skip, that event returned true with
`InterpPosition` still at 0. The normal gameplay camera was active, loading
was closed, Sora was controllable and `gameflow_HE` was 30, but the foreground
remained opaque black.

The camera shortcut now starts KH3's non-blocking `BPTresStartFadeIn` on the
foreground layer for the authored duration, then calls the original completion
in the same event. This preserves the reveal without playing the Matinee,
spawning `back_camera` or waiting six seconds for control. The shortcut only
runs when the level invokes the entrance event. The automatic movie skipper
and the Save Point and Moogle Shop help bypasses are separate.

The patch checks the linked native function parameters, the library object,
the 22-byte wrapper and the original completion event in the 1151-byte graph.
An unknown layout keeps native playback. Repeated observation accepts only
the exact prefixed wrapper. The focused policy test also accepts an optional
pair of unmodified, linked entry and graph captures.

## Regression check

1. With automatic skipping off, start a fresh Olympus visit, clear the
   Cliff Ascent fight and climb the wall to reach `gameflow_HE=21`.
2. Cross the arch and use the native pause menu to skip `he103` and
   `he104` as the skyline appears. Do not jump directly to Thebes or
   reload its autosave, since either can miss the first-entry sequence.
3. Without moving toward the statue, verify that foreground opacity returns
   to zero, the HUD and normal camera return, `ms010s` stays at time zero
   and the completion event returns true. Check `gameflow_HE=30` and an
   inactive battle. Control readiness alone also passes on a black screen.
4. Repeat with automatic skipping enabled and no manual skips. Verify both
   scene requests and that the separate PRE_FG cover also clears.
