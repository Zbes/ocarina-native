# Guest engine modifications: what is possible, and what is not

Written 2027-01-02 for 1.9.13, from the heavy-scene Y700 Gen 4 logs and
the patch structure already in the tree. This page records where the
line sits before anyone spends a week locating a constant the project
would not use.

## The measurement behind the presets

In a heavy scene, frame generation at a 30 fps cap (FG60: 30 cap, 2x
generation with the adaptive hold, Snapdragon GSR, 630-row ceiling)
showed a relative jitter of the shown gaps of CV 0.34 with the source
running at 26.6 fps. The same kind of scene at a 40 fps cap with
generation off showed CV 0.15 with the source at 33.3 fps. Generation
doubles the shown rate on paper, but when the source itself falls
under its cap the midpoints land unevenly and the picture judders
more than the lower, even rate does. That is why 1.9.13's launcher
presets are Smooth (40 cap, generation off, GSR, 720-row ceiling),
FG 60 (30 cap, adaptive generation, GSR, 630-row ceiling) and Quality
(40 cap, generation off, the game's own upscaler on the NPU, 720-row
ceiling), all with variable resolution on, low shadows, fast CPU
cores on and Original anti-aliasing. The presets as combinations have
not been measured on a device yet; the numbers above are the cap and
generation comparison they are built from.

## How the guest is patched today

The game's own code runs natively; it is not recompiled and its
content is not edited. Three layers touch it:

- **The rewriter** (`dm/tools/patch_nso.py`) rewrites the game's
  modules only where Android needs it: `x18`, TLS and system
  registers, SVCs, counter reads. Cuts for one build are keyed by its
  build ID, in the profile's `patches.py` (the game's modules) or
  `dm/tools/sdk_patches.py` (Nintendo's `sdk` module).
- **Profile stubs** (`dm/games/0400486024DEC000/patches.py`) replace a
  located instruction or function head with a branch to a small stub
  the rewriter places, which reads a host-owned state page and returns
  to the game. Each stub is gated by the site's fingerprint, and the
  fixups table records a capability (`FPS_UNLOCK`, `RENDER_SCALE`,
  `SHADOW_TIER`, `DYNAMIC_RESOLUTION`) so the launcher and host only
  offer a setting the packed build actually carries. Where a locator
  fails, the game keeps its own behaviour and a red log line says so.
- **The host** (`dm/host`, `dm/android/loader.c`) writes the state
  page from the player's settings before the game starts, and the
  Vulkan replay (`dm/android/gfx_vk.c`) draws what the game asked for.

The stubs that exist change pacing and drawing parameters the game
itself already reads:

| Stub | What it changes | Why it is allowed |
|---|---|---|
| `frame_step` | The frame ratio: a fixed cap's hold, or the unlocked step from measured time | Pacing: how often the game steps, not what it steps |
| `dynamic_resolution` | Which of the game's own handheld levels is picked | The game's own sizes, chosen by the host's rule instead of a load rule a phone never satisfies |
| `render_scale` | The view sizes for a size between or above the game's levels | Drawing size, the same picture at more or fewer rows |
| `shadow_tier` | The sun shadow maps at the game's handheld (1000 px), docked (1600 px) or largest (3072 px) size | Sizes the game itself names, picked by a setting |

## The policy line

[CONTRIBUTING.md](../CONTRIBUTING.md) is explicit: **the game as
made** -- a setting may change how the game is drawn or paced, never
what is in it. Two more rules bound any guest change: general before
special (a platform rule before a profile key or a build-ID gate, and
fixed addresses run only on the build they were found in), and no
regressions (a gain that costs something elsewhere becomes a setting,
off by default).

That rules out the usual engine-tuning levers, however effective
they would be:

- **LOD distance or bias** -- objects swap detail nearer or farther
  than the game chose: what is drawn changes.
- **Vegetation, grass or foliage density** -- fewer plants than the
  game placed: content removed for speed.
- **Particle counts, spawn rates or lifetimes** -- effects the game
  made, thinned.
- **Draw distance, actor update distance or AI tick rates** -- what
  exists and behaves in the world, changed; gameplay and visibility
  go with it.
- **Texture or mesh quality swaps below the game's own choices** --
  the same picture argument fails once the asset itself is a lesser
  one the game did not pick for this mode.

None of these is implemented, and none is planned as a setting,
opt-in or otherwise: the policy is about what the port is, not about
defaults. A stub could technically write any constant the game
reads; the structure is not the limit, the line above is.

## What remains possible

Within the line, the levers are the host's and the drawing
parameters':

- **Replay efficiency**: descriptor batching, pool placement,
  texture residency and upload scheduling, occlusion done correctly
  -- the same draws for less host and GPU time.
- **Pacing**: pace-slack borrowing, generation midpoint placement,
  the adaptive hold -- when frames are shown, not what they contain.
- **Size and upscaling**: the variable-resolution ceiling and floor,
  GSR against the game's network on GPU or NPU, anti-aliasing after
  the upscale.
- **The game's own quality tiers** where it already has them, as the
  shadow sizes above: a setting may pick among the game's choices.
- **Clocks and cores**: fast-core placement, the GPU clock floor,
  with their heat and battery costs named.

## What a new guest stub would have to show

Before a new stub is written, its change has to answer, in the
commit and the docs:

1. The cause is in the guest or the platform gap, with the faulting
   instruction or the value named -- not a symptom clamped.
2. The site is located by fingerprint and scoped to the build it was
   found in; a miss leaves the game's own behaviour, logged red.
3. The stub's contract with the state page is written down, and a
   capability in the fixups table gates every setting that needs it.
4. It changes drawing or pacing only, by the table above.
5. It is a setting, off by default, if it costs anything anywhere;
   and its on-device A/B (same route, cold and warm apart, frame
   times and the settings line) is recorded, or the change says
   plainly that the effect is unmeasured.
