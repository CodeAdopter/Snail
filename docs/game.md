# Making games

`lib/game` opens a window, reads the keyboard, mouse and gamepad, and draws shapes, text and
images, with sound. It runs on SDL (`lib/sdl3`), which comes with `snailc`, so a game builds and
runs with nothing else installed, on Windows and Linux. For 3D, a GPU renderer and a richer
interface, see [engine.md](engine.md).

## A square that moves

```
snailc init --game mygame
cd mygame
snailc run
```

`snailc init --game` writes a `snail.toml` that mounts the library (`libs = ["game"]`) and a
`main.snail` like this one:

```snail
use game

fn main()
    var win = window("My game", 1280, 720)
    var player = win.center
    while win.frame()
        player += win.move * 300.0 * win.dt
        win.square(player, 40.0, rgb(250, 200, 60))
```

The window opens with a square that W, A, S and D, the arrow keys or a gamepad move. Escape or
closing the window quits.

- `window(title, width, height)` opens a window `width` by `height` drawing units big. Resizing it
  scales the picture to fit.
- `while win.frame()` runs once per frame, 60 or more times a second. Each pass shows what the one
  before drew, clears the window, and reads the input. It returns false once the window closes.
- `win.move` is the direction the player is steering in, no longer than 1. Multiplied by a speed
  and by `win.dt`, the seconds since the last frame, it moves the same distance every second
  however fast the computer is.
- (0, 0) is the top-left corner, and y points down.

## A small game

Enemies that come at the player, and a score:

```snail
use game

struct Enemy
    pos: Vec2
    speed: f32

fn main()
    var win = window("Snail Survivors", 1280, 720)
    var rng = Rng.seeded(1)
    var player = win.center
    var enemies: [..]Enemy
    var spawn = Timer.every(0.5)
    var score = 0

    while win.frame()
        player += win.move * 300.0 * win.dt

        # A new enemy every half second, somewhere on a circle around the player.
        if spawn.tick(win.dt)
            enemies.push(Enemy(player + rng.direction() * 700.0, rng.range(60.0, 120.0)))

        for ref e in enemies
            e.pos = e.pos.move_toward(player, e.speed * win.dt)

        # Clicking an enemy removes it; one that reaches the player ends the game.
        var i = enemies.len - 1
        while i >= 0
            if win.mouse_pressed(MouseLeft) and enemies[i].pos.distance(win.mouse) < 20.0
                enemies.swap_remove(i)
                score += 1
            elif enemies[i].pos.distance(player) < 30.0
                win.quit()
            i -= 1

        for e in enemies
            win.circle(e.pos, 16.0, rgb(220, 70, 70))
        win.square(player, 30.0, rgb(250, 200, 60))
        win.text(16.0, 16.0, "score {score}")
```

`examples/games/survivors` grows this into a full game with weapons, experience and levels.
`snailc init --example survivors` copies it into a folder of your own to play and change.

## The window

| | |
|---|---|
| `win.frame()` | The frame loop; false once the window is closed, Escape is pressed or `win.quit()` was called |
| `win.dt`, `win.time`, `win.frames`, `win.fps` | Seconds since the previous frame (at most 0.1), since the window opened, frames shown, frames a second |
| `win.width`, `win.height`, `win.size`, `win.center` | The drawing area |
| `win.background` | The color each frame starts with |
| `win.quit_on_escape` | Whether Escape quits (true) |
| `win.fullscreen`, `win.fullscreen_on_f11` | Whether the window fills the screen, and whether F11 switches it to the full screen and back (true) |
| `win.set_fullscreen(on)`, `win.toggle_fullscreen()` | Fill the screen or go back to a window from code |
| `win.camera`, `win.zoom`, `win.look_at(p)` | The world position at the top-left corner, the scale, and centering the view on `p` |
| `win.to_screen(p)`, `win.to_world(p)` | Between world and screen positions |

## Input

| | |
|---|---|
| `win.down(W)`, `win.pressed(Space)`, `win.released(Enter)` | A key held, gone down this frame, or come up this frame |
| `win.move` | Steering from W, A, S, D, the arrows, the d-pad and the left stick, no longer than 1 |
| `win.mouse`, `win.mouse_world` | The mouse on the screen, and where it points in the world |
| `win.mouse_pressed(MouseLeft)`, `win.mouse_held(MouseLeft)`, `win.mouse_released(MouseLeft)` | A mouse button gone down this frame, held, or come up this frame: pick up, drag, drop |
| `win.mouse_clicked(MouseLeft)` | A click: the button came up this frame with under 5 pixels of movement since it went down, so the end of a drag is not one |
| `win.clicked(MouseLeft)` | The same as `win.mouse_pressed`: true in the frame the button goes down, as shooting on a press wants; not `mouse_clicked` |
| `win.input.wheel` | Wheel turns this frame |
| `win.input.pad_held(South)`, `win.input.pad_pressed(Start)`, `win.input.pad_axis(RightX)`, `win.input.stick` | The first gamepad plugged in |

Keys are named by their place on the keyboard: `A` to `Z`, `Num0` to `Num9`, `Space`, `Enter`,
`Escape`, `Tab`, `Backspace`, `Left`, `Right`, `Up`, `Down`, `LeftShift`, `LeftCtrl`, `F1` to
`F12` and the rest in `lib/game/keys.snail`. Mouse buttons are `MouseLeft`, `MouseMiddle` and
`MouseRight`. Gamepad buttons are named by position: `South` is A on an Xbox pad and Cross on a
PlayStation pad.

A drag and drop picks a thing up when `win.mouse_pressed(MouseLeft)` is true over it, moves it to
`win.mouse` while `win.mouse_held(MouseLeft)`, and puts it down when `win.mouse_released(MouseLeft)`.
A button that acts on a click, and not at the end of a drag over it, asks `win.mouse_clicked`.

## Drawing

Shapes and images are placed in the world and seen through the camera; text is placed on the
screen, over the world.

| | |
|---|---|
| `win.square(center, size, color)`, `win.box(center, size, color)` | Filled squares and rectangles, centered |
| `win.rect(x, y, w, h, color)`, `win.rect_outline(...)` | Rectangles from their top-left corner |
| `win.circle(center, radius, color)`, `win.circle_outline(...)` | Circles |
| `win.line(a, b, color)`, `win.thick_line(a, b, width, color)` | A line one pixel wide, and one `width` units wide |
| `win.triangle(a, b, c, color)`, `win.polygon(points, color)` | A filled triangle, and a filled convex polygon whose points go around it in order: `win.polygon([p1, p2, p3, p4], color)` |
| `win.text(x, y, text)`, `win.text(x, y, text, color, size)` | Text on the screen in an 8 by 8 pixel font, `size` times as large (2) |
| `win.text_centered(y, text)`, `win.text_width(text)` | Text centered across the screen, and how wide text is |
| `win.text_at(pos, text)` | Text in the world, centered on `pos` |
| `win.screen_rect(x, y, w, h, color)`, `win.screen_box(center, size, color)` | Rectangles on the screen, not moved by the camera: health bars, panels, menus |
| `win.image("player.png")`, `win.sprite(img, center, scale, angle, flip, tint)` | Images from PNG or BMP files, moved, scaled, turned, mirrored and tinted |
| `img.cell(n, w, h)`, `img.part(x, y, w, h)` | Frame `n` of a sprite sheet cut into `w` by `h` cells, counted left to right and then down, and any part of an image, each drawn with `win.sprite`: `sheet.cell((win.time * 8.0) as int % 4, 16.0, 16.0)` plays four frames, eight a second |

Colors come from `rgb(r, g, b)` and `rgba(r, g, b, a)`, each from 0 to 255, or
`Color.hex(0x336699)`; `color.with_alpha(0.5)` makes one see-through.

## Sound

```snail
let hit = win.sound("hit.wav")
win.play(hit)               # or win.play(hit, 0.5) at half the volume
```

Sounds are WAV files. Up to 16 play at once; a seventeenth cuts the oldest short.

A game with no sound files can make its effects from numbers, as sfxr does:

```snail
let coin = win.sound_effect(Coin, 3)        # the kind, and a seed that varies it
let boom = win.sound_effect(Explosion, 1)
win.play(coin)
```

The kinds are `Coin`, `Laser`, `Explosion`, `PowerUp`, `Hurt`, `Jump` and `Blip`. The same kind and
seed always make the same sound, so try seeds until one fits. `sound_recipe(kind, seed)` is the
`SoundRecipe` of plain numbers behind it, which can be changed and made with `win.sound_of(recipe)`:
its `wave` (`Square`, `Saw`, `Sine`, `Triangle`, `Noise`), `pitch` in Hz, `slide` in octaves a
second, `vibrato`, a `jump` in pitch at `jump_at` seconds, the square's `duty`, the loudness's
`attack`, `sustain`, `punch` and `decay` in seconds, `low_pass`, `high_pass` and `volume`.

## 3D in the same window

`use game/scene3d` adds 3D to the window, drawn by [lib/engine](engine.md)'s renderer in light and
shadow (Windows only for now, as the engine's shaders are compiled for Direct3D 12):

```snail
use game
use game/scene3d

fn main()
    var win = window("A turning box", 1280, 720)
    let scene = win.scene3d()
    let box = scene.box(Vec3(1.0, 1.0, 1.0))
    scene.camera.position = Vec3(0.0, 1.5, 4.0)
    scene.camera.look_at(Vec3(0.0, 0.0, 0.0))
    while win.frame()
        scene.draw(box, Mat4.rotation(Quat.axis_angle(Vec3.up(), win.time)), rgb(230, 160, 60))
        scene.show()
        win.text(16.0, 16.0, "fps {win.fps:.0}")
```

- `win.scene3d()` gives the scene. Its meshes come from `scene.box(size)`, `scene.sphere(r)`,
  `scene.plane(w, d)`, `scene.cylinder(r, h)`, or `scene.mesh(&m)` for any `Mesh` built with
  `engine/mesh`; each gives a number that `scene.draw(mesh, model, color)` draws this frame, lit
  by the sun and the sky as the sculpted models' matte look is lit. Every mesh the scene makes
  casts into the sun's shadow and takes it. A color whose alpha is below 1 (`rgba(r, g, b, a)`)
  draws the mesh see-through, after everything solid and without hiding what is drawn after it:
  slime, water, a ghost.
- Colors are sRGB everywhere you give them: `scene.draw`'s tint and `scene.sky(rgb(110, 170, 240))`,
  which sets the background so the picture shows exactly that color. The renderer's own colors
  (`renderer.sky`, `renderer.lighting`, the fog's) are light in linear units before the tonemap,
  so the same numbers come out paler there.
- `scene.model(path)` loads a glTF model, a `.gltf` file with the files it names or a `.glb`
  file, as Blender, Poly Haven and Sketchfab export them: its meshes, PNG and JPEG textures, and
  materials. `scene.draw_model(model, place)` draws it this frame, each part placed by the file's
  node tree and then by `place`. Its parts cast into the renderer's first sun shadow map, all but
  the blended ones (glass, or a shadow baked under a car), which would cast as solid shapes. `scene.model_of(model)` gives the `Model` itself, whose
  `bounds()` helps to size and place it, and whose `animate(m.animation("Walk"), seconds)` plays
  one of its animations, bending skinned and morphed parts ([engine.md](engine.md), `model`).
- `scene.show()` draws the scene through `scene.camera` and puts the picture among the 2D drawing
  at that point, filling the drawing area: 2D drawn after it is on top, as a score wants, and 2D
  drawn before it is covered. A frame that does not call it is plain 2D.
- `use game/sculpted` draws models made with lib/sculpt: `scene.sculpted(solid)` sends one at
  levels of detail and `scene.draw_sculpted(&model, place)` draws the coarsest that shows no
  difference on screen, `draw_sculpted_all(&model, places)` many copies; `solid.collider()`
  answers collisions from the same triangles, and a `ColliderSet` answers for many props at once.
  `scene.live_sculpted(model_fn)` keeps a model live under `snailc run --hot`, made again with
  its collider whenever the code changes, and `scene.draw_look(mesh, place, color, glossy())`
  draws a plain mesh in any of sculpt's looks ([sculpt.md](sculpt.md), "In a game").
- `scene.sun(over: Aabb, toward = Vec3(0.45, 0.8, 0.4))` lights the scene with a sun shining
  from `toward` and turns its shadow on over the box `over`: what lies in it casts and takes
  shadows. Shadows are as sharp as the box is small, so a game whose camera follows a player calls
  it each frame with a box of a few meters around the player.
- `scene.renderer` is the engine's `Renderer`, with its materials, fog and bloom.
  `scene.renderer.bloom_levels = 5` makes light brighter than `bloom_threshold` (1, a white
  surface in full sun) glow, such as a part with a `glow(2.0)` look; `bloom_strength` (0.5) is
  how much of the glow is added.
- Under `snailc run --hot`, a change patched in leaves the scene drawing as it was. A reset hands
  the program starting over the same scenes again, with a new camera, and a mesh asked for again
  with the same vertices is the same mesh, as a model asked for again by the same path is the same
  model, so a reset makes nothing new on the GPU.
- The first `scene3d()` moves the window's 2D drawing from SDL's renderer onto a Direct3D 12
  device that the engine draws with too, which takes about a quarter of a second; the images
  loaded so far move with it. A game that never asks for 3D keeps SDL's renderer, which starts
  faster and runs anywhere.

The rest of lib/engine (its UI canvas, mixer, fixed-step clock, and recording and replay) runs on
the same `Window` through its `App` (engine.md).

## Changing a game while it runs

`snailc run --hot` keeps the window open while you change the game: each save comes in at the next
frame, new struct fields and all, and a crash pauses the game until a fix comes in
([tooling.md](tooling.md#changing-a-running-program)). From another terminal, `snailc hot shot`
saves a picture of the next frame, and `snailc hot send` plays input the game reads as the
player's: `"press Space"` and `"hold Right 30"` (frames) for keys, and for the mouse, in drawing
coordinates:

| Message | Plays |
|---|---|
| `mouse 400 300` | The pointer moves there |
| `click 400 300`, `click 400 300 Right` | The pointer moves there, the button goes down in the next frame and comes up in the one after, so `win.mouse_clicked` sees a click |
| `down`, `up Right` | A button goes down, or comes up, where the pointer is |
| `drag 100 600 500 300 20` | The pointer moves to the first point and the button goes down there, the pointer moves to the second over 20 frames (10 when left out), and the button comes up: a drag and drop |
| `wheel -2` | The wheel turns two notches toward the player |

A button is `Left` (when none is named), `Right` or `Middle`. Mouse steps play one a frame, in the
order they came, and a pointer that a message placed stays there until the player moves or clicks
the real mouse, so a shot taken after it shows what the pointer is over. `snailc hot reset` starts
the game over in the same window.

Any other message, such as `snailc hot send "level 3"`, is the game's: the window keeps it in
`win.message` for one frame, and the game answers it with `hot_reply` and clears it:

```snail
use game

fn main()
    var win = window("Levels", 1280, 720)
    var level = 1
    while win.frame()
        if win.message.len > 0
            let text = str(win.message)
            if text.len > 6 and text[0..6] == "level "
                level = parse_int(text[6..text.len]) as int
                hot_reply("level {level}")
                win.message.clear()
        win.text(16.0, 16.0, "level {level}")
```

A message the game leaves in `win.message` gets the window's error at the next frame, so a game
that takes no messages of its own needs no code for them.

## Testing a game

`SNAIL_GAME_FRAMES=600 snailc run` runs a game for 600 frames without a screen or speakers, then
ends it: a quick check that it starts and runs without an error. `tools/test` runs the games in
`examples/games` this way.

With `SNAIL_WINDOW_FOCUS=0` in the environment a window shows without taking the keyboard, so a
person working at the machine while an agent runs a game keeps typing where they were;
`SDL_AUDIO_DRIVER=dummy` keeps the game silent.

A game can also play itself without a screen and save what it shows. With
`SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen")` and `SDL_SetHint(SDL_HINT_AUDIO_DRIVER,
"dummy")` at the start of `main`, the window opens nowhere, and `win.take_message(...)` takes the
messages `snailc hot send` sends: `"hold Right 60"` holds a key for 60 frames, `"press Space"`
presses one, `"click 400 300"` clicks, `"drag 100 600 500 300"` drags, and `"shot path.png"` saves
the frame being drawn once it is drawn, wherever in the frame it is asked for. `win.replied` holds
the window's answer to the last message it played, such as an error for a message it could not. A
message of the game's own given in the middle of a frame stays in `win.message` through the next
frame, the first the game's loop sees from its start.

## Everything else

`use game` also brings in all of [lib/math](math.md): vectors, colors, random numbers (`Rng`),
noise, springs and easing, shapes and collision tests, and a spatial grid for finding what is
near a point among many enemies. Underneath is SDL itself (`lib/sdl3`), whose every function a
game can call, through `win.renderer` and `win.sdl`, for what `lib/game` does not cover.
