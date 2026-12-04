# The engine library

`lib/engine` is for 3D games and games with a rich interface. It draws with the GPU through SDL's
GPU API: meshes with materials, sun shadows, fog, glass, post passes and upscaling. It has a UI
canvas with layout, TrueType text, SVG paths and effects, and a mixer with sound layers, sound
graphs, reverb and streamed music. Around them sit the window, input, a fixed-step clock, recording
and replay, screenshots and shader hot reload.

Where `lib/game` is the quickest way to a 2D game, `lib/engine` is the layer underneath a bigger
one. Both draw in the same `Window`, lib/game's, with the same `Input` and keys:

- **3D in a lib/game window.** `use game/scene3d` and `win.scene3d()` put the engine's renderer
  into a game's window, the picture drawn among the 2D shapes where `scene.show()` is called
  ([game.md](game.md#3d-in-the-same-window)). This is the quickest way to 3D.
- **The whole engine.** `App`, below, holds a `Window` opened without SDL's 2D renderer, the GPU
  device that presents to it, the clock, the mixer, and recording and replay.

It comes with `snailc`, mounted by name:

```toml
libs = ["engine"]
```

It runs on **Windows only** for now: the shaders are compiled to DirectX's format, and a few GPU
features call Direct3D 12 directly. The library is not yet stable; its interfaces may change
between releases.

## A turning box

```snail
use engine
use engine/mesh/shapes

fn main()
    var app: App
    app.open("A turning box", 1280, 720)
    app.start_audio(1)
    var renderer: Renderer
    renderer.init(&app.gpu)

    # A box built on the CPU, sent up to the GPU once, and drawn by its number every frame.
    var box: Mesh
    box.init(24, 36)
    add_box(&box, Vec3.splat(1.0))
    var box_gpu = app.gpu.upload_mesh(&box)
    let cube = renderer.add_mesh(&box_gpu)

    # The UI, drawn over the scene by the renderer.
    var ui: UiCanvas
    ui.init()
    var ui_gpu: UiRenderer
    ui_gpu.init(&app.gpu, &ui, CaptureFormat)
    renderer.ui = &ui_gpu
    let face = ui.open_font(embed("assets/font.ttf"))

    var camera: Camera
    camera.init()
    camera.position = Vec3(0.0, 1.5, 4.0)
    camera.look_at(Vec3(0.0, 0.0, 0.0))

    while app.frame()
        let t = app.clock.time as f32
        if app.input.pressed(Space): app.mixer.play(Sound.tone(0.3, 440.0))
        renderer.draw(cube, Mat4.rotation(Quat.axis_angle(Vec3.up(), t)), rgb(230, 160, 60))
        ui_begin(&ui, &app, &app.input)
        ui.text(16.0, 16.0, "Space plays a tone, F11 fills the screen", UiTextStyle(face: face, size: 20.0, color: rgb(240, 240, 240)))
        ui_end(&ui, &app)
        var frame = app.gpu.begin_frame()
        renderer.finish(&frame, &camera)
    app.gpu.wait()
    ui_gpu.release()
    renderer.release()
    app.close()
```

`use engine` reads the parts most games use: the app, camera, meshes, glTF models, renderer, UI and
mixer. Every file can also be used by itself, as `use engine/mesh/shapes` is above.
`assets/font.ttf` is any TrueType font beside the program.

## What is in it

| Folder | What it holds |
|---|---|
| `platform` | `App`: lib/game's window, the GPU device, `input` and `live` input, the clock, the mixer, recording and replay. `Clock` steps the simulation at `StepRate` (60) steps a second however long frames take. Files, the command line, and failures shown in a message box. Keys, mouse and gamepad are lib/game's, shared with every window |
| `gpu` | `Gpu` over SDL's GPU API: pipelines from `PipelineDesc` (blend, depth, cull, vertex layout), textures and render targets, buffers refilled every frame, frames and passes, screenshots, GPU timing, variable-rate shading, and shaders compiled again while the program runs (`gpu.hot_reload`) |
| `render` | `Renderer`: meshes drawn instanced by material in linear light into a half-float target, then tonemapped. Materials from `MaterialDesc` with shaders of their own, soft sun shadow maps, exp2 and height fog, glass that sees what lies behind it, post passes before the tonemap and screen passes after, a bloom chain and a game's own finish in place of the tonemap, upscaling, and frames read back for clips |
| `mesh` | `Mesh` (position, normal, uv and colour a vertex), shapes (`add_plane`, `add_box`, `add_sphere`, `add_cylinder`, `add_cone`, `add_disc`, `add_ring`, `add_torus`, `add_capsule`), meshes rebuilt every frame, and polygons with holes cut into triangles |
| `model` | `Model`s read from glTF 2.0 files by `load_model` or a `GltfReader`, which says why a file cannot be read: .gltf files with their buffers and images beside them or in data URIs, and .glb files. A model holds triangle meshes with normals, texture coordinates and vertex colors, the node tree of the default scene with every node's world transform, textures with their samplers, materials in the metallic-roughness and specular-glossiness models, skins, morph targets and animations. `model.animate(model.animation("Walk"), seconds)` poses the nodes and morph weights as an animation has them, by linear, step or cubic-spline keys, looping or holding its last pose. `decode_image` turns an image into RGBA pixels: PNG through SDL, and baseline or progressive JPEG with any chroma subsampling through `model/jpeg`. `upload_model` sends a model to the GPU as a `GpuModel`, its images decoded on threads of their own and mipmapped, with a renderer material for each of its materials drawn by `shaders/gltf.hlsl`: base color, metallic-roughness or specular-glossiness, normal, occlusion and emissive images, masked and blended alpha, and two-sided faces, lit by the sun, its shadow and the hemisphere, with a reflection of the hemisphere for metals. `gpu_model.draw(&renderer, &model, place)` draws the scene, and `gpu_model.cast_shadows(&renderer, &model)` makes every part but the blended ones cast into the sun's shadow maps. A draw whose part bends, by a skin or morph targets, has a copy of the part's mesh bent on the CPU (`model/deform`) whenever the pose changes and sent with the next frame, so the shadows and materials need nothing more; a model shows one pose of its bent parts a frame. `merged_mesh()` builds the whole scene as one `Mesh` colored by material. Files that require Draco or meshopt compression are refused |
| `scene` | `Camera`, perspective or orthographic, with orbit and fly controls and rays from the screen |
| `ui` | `UiCanvas`, drawn by `UiRenderer`: boxes, rings and paths with fills, gradients, shadows and borders; layout in rows, columns and stacks with scrolling; TrueType text with kerning, vertical text, outlines and blur; SVG path data; and materials such as `UiMatBar` (a liquid health bar), `UiMatCooldown`, `UiMatGlow`, `UiMatShine`, `UiMatGlass` and a game's own |
| `audio` | `Mixer`: one-shot `Sound` layers (`noise`, `tone`, `fm`, `clip`, `loop`), placed in 3D or not; clips decoded whole from Ogg Vorbis, MP3 or WAV (`SampleBuffer.decoded`, `SampleBuffer.from_wav`); looping `Bed`s such as wind or a drone; sound graphs of oscillator, sample, filter, gain, panner, wave shaper and constant nodes, as Web Audio builds them, played on buses with a convolution reverb and a compressor; a reverb; and music decks streaming Ogg Vorbis and MP3 with loops, crossfades and ducking |
| `core`, `desktop` | Sorting, text helpers, named values a running program can change, and a crash report |
| `shaders` | The HLSL the renderer and UI are drawn with. A game's own shaders include `engine/shaders/three.hlsli` for the scene's lighting, shadows and fog |

## The app

`app.frame()` runs once a frame and returns false once the window closes or `app.quit()` is
called. A game that wants to ask before it closes sets `app.hold_close` and is told with
`app.close_asked` instead.

By default **F11** switches the window to the full screen and back (`app.fullscreen_on_f11 = false`
leaves the key to the game; `app.window.set_fullscreen(on)` and `toggle_fullscreen()` switch it from
code), and **F12** saves a screenshot.

`app.window` is lib/game's `Window`, opened with `Window.open` and no 2D renderer: `sdl` is the SDL
window, `pixel_width` and `pixel_height` its size in pixels, `width` and `height` its size in
points, `density` the pixels a point, and `resized` is true in a frame whose size changed.
`app.input` and `app.live` are lib/game's `Input`: `down`, `pressed` (a tap shorter than a frame
counts), `released`, `tapped`, `mouse`, `pad`, `typed_text()`, and lib/game's `move` and `stick`.

Every program using `App` reads these from its command line:

| | |
|---|---|
| `--frames N` | Quit after N frames, so a test can run unattended |
| `--screenshot file.png` | With `--frames`, save a picture of the last frame |
| `--width W`, `--height H` | The window's size |
| `--no-vsync` | Draw as fast as the GPU can, for timing |
| `--gpu-times` | Time each part of the GPU's frame and print the averages at the end |
| `--remote` | Take commands from a `remote` folder beside the program while it runs |
| `--hidden` | Keep the window hidden: frames draw into a stand-in of its size and nothing reaches the screen. `SNAIL_ENGINE_HIDDEN=1` in the environment does the same, for test runners |

`App.gpu_debug` turns on the GPU's validation layer and `app.gpu.hot_reload` recompiles shaders when
their files change. Both are on in `config.snail`'s defaults for development; a release sets them
off before `app.open`.

Under `snailc run --hot` ([hot.md](hot.md)) the app also takes messages from `snailc hot`: `snailc
hot shot` saves a picture of the next frame, and `snailc hot send` plays input the game reads as
the player's, `"press Space"`, `"hold Right 30"` (frames) or `"click 400 300"` (window pixels), or
runs a remote command: `pause`, `play`, `step 1`, `speed 0.5`, `knobs`, `get name` and `set name
value`. Any other command waits for the game, which takes it from `app.remote.next` as it takes the
remote folder's. A reset (`snailc hot reset`) keeps the window, the GPU device and the sound
output, so `app.open` finds them open, and so does a checkpoint coming back (`snailc hot restore`).
From a checkpoint on, the app records the input of each frame (`app.hot_take`); in a loop
(`snailc hot loop`), when a change brings the checkpoint back, it plays that input again, so the
game reaches the same moments under the new code.

## Drawing cheaply

- `renderer.materials[m].rate = Shade2x2` shades a material's pixels a 2x2 block at a time where the
  GPU can (variable-rate shading), its edges and depth still sharp: for mist, fog and glow.
- `renderer.init(..., compact: true)` draws the scene into three small floats a pixel
  (R11G11B10) instead of half floats, half the bytes, which tells most with multisampling. There is
  no alpha in the target and light keeps about two decimal digits, enough for a finish that dithers.
- `renderer.bloom_levels`, `bloom_threshold` and `bloom_spread` make a bloom chain: the light past
  the threshold halved in size level by level, then read back up through a tent, each wider blur
  `bloom_spread` times the last (`render/bloom`). The tonemap adds it back `bloom_strength` times
  over, so setting `bloom_levels` alone makes bright things glow; a finish of the game's own
  (`set_finish`) reads it instead. The threshold (1 to start) is the scene's linear light before
  the exposure, a white surface in full sun; the spread starts at 0.7 and the strength at 0.5.
  `bloom_weight` is what its weights sum to. A NaN
  or an infinity in the scene goes into the chain as black, so a shader that breaks one pixel spoils
  only that pixel, not a square of it as wide as the deepest level reaches.
- Three's vertex shaders bend normals by the instance's matrix (`three_instance_normal`). An axis
  scaled to nothing, as a thing growing from nothing has for a frame, takes the cofactors' normal,
  so a box flattened to no height still faces up.
- `renderer.set_finish(fragment, block, bytes)` puts a game's own last pass in the tonemap's place,
  reading the scene at t0, the bloom at t1 and its block at b1, so grading and tonemap are one read
  of the scene.
- A sun's map drawn again only in parts (`SunShadow.parts`) draws only the instances whose ball
  (`GpuMesh.middle`, `radius`, found when a mesh goes up) reaches a part.

## Testing

`tests/engine` holds the library's tests: each `NAME.snail` prints `NAME.out`. `tools/test` builds
each with `--lib engine` and runs it in a folder of its own with `SNAIL_ENGINE_HIDDEN` set, so no
window shows. A test with `fuzz` blocks, such as `model_gltf`, must also pass `snailc test`, which
replays the crashes saved in `tests/engine/fuzz/`. Five of the tests also write a PNG of what they
drew; those pictures are not yet compared against reference images.

## Not yet

- Linux: the shaders need compiling to SPIR-V for Vulkan, and the Direct3D 12 calls (GPU timing,
  variable-rate shading) a fallback.
- The files that are not Snail, such as the shaders, the music decoders and DXC, are listed in
  [dependencies.md](dependencies.md).
