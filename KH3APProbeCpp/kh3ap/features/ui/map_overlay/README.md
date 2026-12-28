# Map overlay implementation

`map_overlay_service.cpp` owns lifecycle/input and the public facade. Neighboring
components own area maps, minimaps, layout, markers, movie bindings and display
operations. `service_impl.h` owns shared state; `gfx_bindings.h` holds weak
movie/function identities. Keep scratch storage and metadata caches single-owned.
[UI movie authoring](../../../../../docs/MOVIE_SOURCES.md) covers source generation.

## Chest discovery and completion

`map_overlay_service.cpp` consumes the shared native chest-activation and
completion notifications. `markers.cpp` keeps a weak roster, requests one
catch-up scan on world change and removes expired actors without rescanning.
Both activation states are observed so inactive unopened boxes retain markers.
Queue overflow or off-thread arrivals request recovery scans. Closing/reopening
the UI retains the roster and queued arrivals.

`MapOverlayChestSchedule` requests one resident emblem scan and a chest
completion check on first presentation or texture change. Later chest events
only invalidate completion. A roster change or completion
notification refreshes unopened state; unknown state, fake boxes and foreign-world
actors stay hidden. Position/projection work remains separate from discovery.

The native chest palette supplies treasure-to-Keyblade identities. Ownership is
shared by both maps and invalidated by grants, reconciliation epochs, seed/player
or pawn/menu/cutscene changes. Failed reads stay dim/hidden and retry on marker
updates. Icon selection does not alter interaction gates or physical palettes.
The locked-chest key hint uses the same roster refresh. Changes to keybind
visibility, inventory or the published palette also wake it between refreshes.
An incomplete hint write retries until the clip is ready or the map closes.

## Other markers and update boundaries

- Emblems reuse the tracker's weak detector list and native recorded state.
  Construction events add detectors. Context changes and queue overflow request
  a catch-up scan on the next visible update. Photos, rewards and restores
  refresh completion. Pending work or an unavailable photo observer falls back
  to a live completion query without consuming the capture transition.
  Half-second snapshots check the owner's `OwningWorld` and read live detector
  positions, including moving boat attachments.
- Ingredients bootstrap once per pawn, then use actor creation and deletion
  notifications. The visible map retries pending actors until ready or removed.
  Only roster changes rebuild the sorted list and group duplicate spots.
  Prize and loot release events mark groups collected. Half-second snapshots
  still read visibility and location because actors can hide or move in place.
  Generated spawn-rate metadata filters markers independently of AP checks.
  Neither discovery nor snapshots run with collectible icons hidden on both maps.
- Save points mirror the native minimap's visible markers twice per second
  through its resident `addMarker` method, reusing at most 64 animated symbols.
- Moving map/minimap geometry uses the existing 16 ms gate. Closing the large
  map leaves enabled minimap icons active.
- A bound HUD and navigation movie with an empty texture field can wait for
  a native selection or player change when no movie or input needs work.
  The selector signals every completion, including a reload of the same row.
  Map lifecycle and icon setting changes clear the observation. Missing owners,
  stale textures, handoffs and an unavailable selector keep live checks active.

## Projection and presentation

Match `NaviMapData` rows by `TextureAsset`, not row name: Caribbean row and texture
names differ. Recover native texture position/heading by reversing the minimap
canvas transform; compare projected Sora position against the stock marker and
suppress collectible icons on disagreement. Preserve stock keyblade orientation.
Clip to texture bounds; height chevrons use current Sora/marker z and a 600-unit
threshold. Minimap icons stay upright and smaller, without height chevrons.

Layers use priorities HudRight 120, area map 121, large-map icons 122 and minimap
icons 123. Set priorities before registration; modal menus remain above them.
Both overlay layers start hidden until texture dimensions, layout and markers
are ready. Clip from local (0, 0) with matching map-relative offsets. Verify
transforms on the following update, accept pixel rounding and bound repair retries.

Each active minimap update reads live player geometry, HUD visibility and both ancestor
transform chains. The display reader borrows its function and layout only
within that update. Across updates, weak class identities guard the cached
navigation field layout and weak object identities guard the ancestor lists.
Scaleform can return fresh wrappers when reading the same parent. The projection
cache compares the live transforms and the boundary between the HUD and canvas
chains, so wrapper replacement alone keeps the calibration. A new owner, viewport
or texture clears it. Same-movie reparenting can take up to 100 ms to discover.
Position caches retain only scalar values.

L3/F8 closure hides and pauses the area movie while preserving decoded art,
texture and layout. Reopening refreshes Sora/collectibles before reveal. Menus,
lost gameplay readiness, pawn or area changes discard it. Save-point pools follow
that movie's lifetime. Temporary movies do not capture OS input.

The large map uses the current HUD and navigation fields for both geometry
and stock map suppression. The HUD's native map proxy supplies the clip, with
the ActionScript member path available during proxy setup. Remember the original
opacity on first display and restore it through the weak HUD owner on close.
Check the live texture against its weak identity before resolving the asset path.

## Movie and palette contract

The area movie reuses the live minimap's resident movie/texture and stock player
marker in a separate transient GFx player. The collectible movie is generated
from the runtime's ActionScript and original artwork, then embedded as RCDATA.
The DLL reads its mapped bytes once; it needs no external movie or icon pak.

`APMapChestIcon` calls `super()` and stops at construction. C++ controls projection,
zoom, clipping, palette and visibility; ActionScript installs no frame listeners.
The fixed compiler scaffold replaces both classes on generation so obsolete
constant-pool entries do not accumulate. Commit sources, generated movie and
metadata together; normal builds check hashes without invoking the authoring tools.

`MAP_COLORS` in `build_chest_icon.py` owns exact sRGB tints. Frame one is the
original chest; sorted Keyblade frames share shaded vector art. Select a stopped
frame only when appearance changes; frame identity participates in pool reuse.
The legend uses the same tint table, named sprites and vector glyphs. Eligible
rows compact without resizing text/swatches or moving the centered map viewport.
Its layer sits above markers; the battle-level display retains its own lifecycle.

## Validation

Run the runtime tests for projection/input/legend geometry, chest scheduling and
resource structure. Verify live travel, loaded/streamed boxes, opening completion,
unknown ownership, palette changes, different texture rows, viewport resizing and
both map layers. Native object-field caches retain validated property metadata
under weak class identity; values and reciprocal possession are still read live.
The large-map bulk display-info path must agree with member reads for position
and heading, including its unsupported-layout fallback.

Compare cold initialization with cached reopen using matched scenes. Cached
projection and fewer GFx calls alone do not establish an FPS improvement. Keep
native geometry timings distinct from GPU rendering and end-to-end input latency.
