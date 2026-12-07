# Visual observations

RGB frames are rendered from the authoritative match state by **the game's own scene and fighter art code**
(`src/FigureArt.cpp`, `src/SceneRenderer.cpp`), drawn through a small `Canvas` interface. The game draws
with the raylib backend (GPU); the SDK draws with a CPU rasterizer (`SoftwareCanvas`): no window, no
OpenGL, no display server, no GPU. Both use the same assets, sprite selection (`AnimationController`),
fighter placement and draw order.

## Modes

`MatchSession(..., observation_mode=...)`, the same keyword in `UFCGymEnv` / `UFCParallelEnv`, and
`observation_mode` / `visual` / `perturbation` in evaluation configurations:

| Mode | `AgentObservation` | Gymnasium space |
|---|---|---|
| `state` (default) | `vector` (schema 1 or 2) | `Box(float32)` |
| `rgb` | `image` only; `vector` is empty and `to_dict()` raises, so no structured state leaks into an image-only policy | `Box(uint8, (H, W, C))` |
| `multimodal` | `vector` and `image` of the same post-step state | `Dict(state=Box, rgb=Box)` |
| `semantic` | `text` built from the public `vector` (see [MULTIMODAL_AGENTS.md](MULTIMODAL_AGENTS.md)) | `Text` |

State-only sessions never create a renderer (no rendering cost).

## `VisualConfig`

| Setting | Default | Meaning |
|---|---|---|
| `width`, `height` | 84, 84 | 16..512; presets `VisualConfig.preset("84" / "128" / "224" / "256")` |
| `grayscale` | false | luma `round(0.299 R + 0.587 G + 0.114 B)`, one channel |
| `frame_stack` | 1 | last K sampled frames on the channel axis, oldest first; at reset the first frame fills the stack; a reset never keeps frames of the previous episode |
| `sample_every` | 1 | a new frame every N control steps; the last frame is held in between |
| `camera` | `arena` | `arena`: the game's widest framing (fixed); `broadcast`: the game's follow-and-zoom camera (same formula, without screen shake) |
| `aspect` | `crop` | fit the 16:9 view: `crop` (around the fighters' midpoint; keeps the floor), `pad` (letterbox), `stretch` |
| `view` | `absolute` | `absolute`: the same arena image for both sides; `ego`: mirrored horizontally when the observer faces left, so the observer always faces right. Mirroring also mirrors stances (an orthodox fighter looks southpaw) and the markers' screen sides |
| `background` | true | the arena image; false: a flat dark background |
| `markers` | true | the game's corner markers above the heads: side 0 red, side 1 blue (how a policy tells the fighters apart) |
| `hud` | false | simple health and stamina bars (no text); public information only |
| `assets_dir` | auto | the game's `assets/` folder; see below |

Frames are `uint8`, `HWC`, RGB, values 0..255, read-only arrays. The image of a step shows the state **after**
that step - the same state as the numeric observation (tested). Memory is bounded: one renderer per
session, `frame_stack` frames per side.

## Assets

With the game assets (painted fighter sprites and the arena image) the frames look like the game. The SDK
looks for them in `assets_dir`, then `UFC_ASSETS_DIR`, then the repository checkout, then `./assets`
(a folder counts only if it contains `backgrounds/octagon.png`). The Windows and Ubuntu game packages and
the repository contain them; the wheels do not (77 MB). Without assets the renderer draws the game's
procedural fighter art (the figure the game itself uses when sprites are missing) on a plain dark arena;
this fallback background is **not** the game's procedural arena art. The evaluation manifest records which
of the two was used. Asset keys are validated (lower-case relative paths ending in `.png`, no `..`, no
absolute paths), and only PNG files are decoded (stb_image, PNG only).

## What differs from the window

Same code and assets, different rasterizer and no wall-clock effects:

- not drawn: camera shake, hit particles and impact rings, floating combat text, crowd camera flashes,
  the text tags above the markers and the game's text HUD (all random, time-based or text);
- edges are not anti-aliased (the window uses 4x MSAA); textures use bilinear box-filtered sampling
  instead of the GPU's trilinear mipmapping; circles are exact instead of polygon fans;
- the arena camera background is copied from a pre-scaled layer at whole-pixel offsets.

Pixel equality with window screenshots is therefore not claimed. What is claimed and tested: the same
build renders the same frame for the same state (two sessions with the same seeds, and the live server's
renderer vs a local one in the same process); rendering never changes the simulation (identical per-step hashes with rendering off,
on, multimodal, Legacy and Advanced). Exact pixels across operating systems or compilers are not
promised (floating-point differences in the rasterizer).

The game itself now draws fighters through the same moved code: on Windows the 14 deterministic screens of
the game's `--capture` sequence (menus, fighter select with sprites and portraits, loading) are pixel-identical
to the 2.3.0 executable; the battle screenshots of that sequence use random match seeds and cannot be
compared run to run.

## Live frames

Sessions created with `create_match(..., render=True)` (protocol 2) keep a server-side renderer that is
advanced with every step. `LiveMatch.frame(width, height, camera=..., aspect=..., hud=..., markers=...,
background=...)` returns the current state as `uint8 (H, W, 3)`. Bounds: 16..256 px per side, RGB8 sent as
base64 in one JSON line (at most 262,144 characters); the request is read-only and never advances the
match; sessions without `render` refuse frames (`frames_disabled`); before the first reset: `not_reset`.
The server finds assets with `ufc-server --assets DIR` or the same lookup as above. Frames rendered by the
server are identical to the local renderer for the same seeds and actions (tested).

## Performance (Windows laptop, i5-1235U, one core, Release build)

| Size | arena camera | broadcast camera |
|---|---|---|
| 84 x 84 | 0.5 ms | 3.4 ms |
| 128 x 128 | 1.0 ms | 7.4 ms |
| 224 x 224 | 3.3 ms | 23.6 ms |
| 256 x 256 | 4.7 ms | 31.6 ms |

Per frame with the game assets, both fighters in view, after the first frame (the first frame decodes the
PNGs, about 0.1 s). Procedural fallback art: under 1 ms at 128 x 128. See
[PARALLEL_SIMULATION.md](PARALLEL_SIMULATION.md) for throughput with images.
