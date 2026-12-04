# The sculpt library

`lib/sculpt` makes 3D models from code. A model is a solid: basic solids joined, cut and blended.
The library keeps the solid as a distance field, a function that says how far any point is from
the surface, and derives everything else from it: the triangles to draw, the model's measures, a
picture to review, and checks that find a floating or buried part before anyone looks.

It is built for models written by an AI, or by a person who thinks the same way: in parts and how
they relate ("the ears stand on the head"), not in coordinates worked out by hand. What comes back
is text that can be acted on, such as `'ears' floats: it is 0.035 from 'head'`, and pictures with
rulers.

It comes with `snailc`, mounted by name:

```toml
libs = ["sculpt"]
```

The library is plain Snail over `lib/math` and `lib/base`, and runs on Windows and Linux. The
window that shows a model while its code changes is `game/workshop`, in `lib/game`. The library
is new and not yet stable; its interfaces will change.

## A snowman

```snail
use sculpt

fn snowman(s: *Sculpt) -> Solid
    let white = rgb(245, 245, 250)
    let body = s.sphere(0.5).move(Vec3(0.0, 0.5, 0.0)).part("body", white)
    let head = s.sphere(0.3).on(body.top(), lift: 0.2).part("head", white)
    let nose = s.cone(0.05, 0.3).on(head.front()).part("nose", rgb(240, 130, 40))
    let arm = s.capsule(body.left().sink(0.05), body.left().lift(0.4) + Vec3(0.0, 0.2, 0.0), 0.03).part("arms",
        rgb(90, 60, 40)).mirror()
    return body.union(head, blend: 0.05) + nose + arm

fn main()
    var s: Sculpt
    let model = snowman(&s)
    var report = model.check()
    report.print_all("snowman")
    var picture = model.sheet()
    picture.save("snowman.png")
```

```text
snowman: 4 parts, 5 solids, in one piece
  size 1.860 x 1.500 x 1.000, from (-0.930, 0.000, -0.500) to (0.930, 1.500, 0.500)
  volume 0.6345, lowest point y = 0.000
  no problems found (gaps narrower than 0.0076 are not seen)
```

`+y` is up and a model faces `+z`. Its own left is `+x`, as glTF has it, so `+x` is on the right
of a picture taken from the front. Lengths are whatever the model says they are; angles are
degrees.

## Solids

A `Sculpt` is the workspace solids are made in, and a `Solid` is a handle to one of them. A solid
never changes: every operation returns a new one, so a solid can be used in several places.

| | |
|---|---|
| `s.sphere(radius)` | A ball around the origin |
| `s.box(size, round)` | A box `size` along each axis, its edges rounded by `round` |
| `s.capsule(from, to, radius, end_radius)` | A round limb between two points, as thick as `radius` at `from` and `end_radius` at `to` |
| `s.cylinder(radius, height, round)`, `s.cone(radius, height, top_radius)` | Around the origin, along y |
| `s.torus(radius, thickness)` | A ring around the y axis |
| `s.ellipsoid(size)` | A ball stretched to `size` along each axis |
| `a.union(b, blend)`, `a + b` | Both as one. With `blend`, they melt into each other over that distance |
| `a.subtract(b, blend)`, `a - b` | `a` with `b` cut out |
| `a.intersect(b, blend)`, `a & b` | What both share |
| `a.move(by)`, `a.at(point)` | Moved by a vector, or so that its origin is at a point |
| `a.turn(axis, degrees)`, `a.scale(factor)`, `a.stretch(factors)` | Turned or scaled about its own origin |
| `a.mirror(normal)`, `a.flipped(normal)` | The solid with its mirror image across a plane through the origin (x = 0 unless given), or the image alone |
| `a.ring(count, axis)` | `count` copies turned evenly around an axis |
| `a.grow(by)`, `a.shell(thickness)` | The surface moved out (or in), or the solid hollowed to a wall |
| `a.part(name, color)` | The solid as a named, colored part of the model |

A solid has a frame, its own origin and axes: a ball's origin is its middle, and a capsule's is
its first point, with its y axis along it, so a capsule turns about its first end as a bone turns
about its joint. A combined solid keeps the frame of its first solid.

## Placing by anchors

An anchor is a point of a solid's surface with the direction the surface faces there. Models are
placed by anchors, so a change to one solid carries what stands on it.

| | |
|---|---|
| `a.surface(direction)` | The anchor where the line from the solid's middle along `direction` leaves it |
| `a.top()`, `bottom()`, `left()`, `right()`, `front()`, `back()` | The six sides |
| `anchor.lift(by)`, `anchor.sink(by)` | The point `by` outside the surface, or inside it: where a limb that grows out of the solid starts |
| `b.on(anchor, lift)` | `b` with its origin on the anchor and its y axis along the anchor's direction, so it stands out of the surface |
| `a.end()`, `a.along(share)`, `a.axis()` | A capsule's far end, a point along it, and the way it runs |
| `a.aim(direction)` | Turned so its y axis points along `direction` |
| `a.grounded(height)` | Moved straight up or down so its lowest point is at `height` |
| `a.bounds()`, `a.size()`, `a.center()` | The smallest box around the solid, its size and its middle |

## Checks

`solid.check()` returns a `ModelReport`: the model's parts, basic solids, pieces, box, volume, and
its `findings`. `report.print_all(name)` prints them, each problem on a line that starts with the
file and line of the program that made the solid, as a compiler's error does:

```text
broken fox: 12 parts, 18 solids, in 3 pieces
  size 0.340 x 1.024 x 1.514, from (-0.170, 0.000, -0.892) to (0.170, 1.024, 0.622)
  volume 0.0988, lowest point y = 0.000
  problem: main.snail:20:95: 'ears' floats: it is 0.035 from 'head'; moving it by (0.013, -0.032, 0.005) closes the gap
  problem: main.snail:38:29: this sphere never shows: it is buried in the model or cut away
  problem: main.snail:39:26: this box cuts nothing: it does not reach the model
```

- **A piece that floats** is joined to nothing. The finding names its part, the part of the model
  nearest to it, the exact distance between them, and the move that closes the gap.
- **A solid that never shows** shapes the surface nowhere: it is buried, or cut away.
- **A cut that cuts nothing** does not reach the model.

Pieces are found on a grid, so a gap narrower than a cell (`report.cell`) is not seen; the
distance of a floating piece is then measured between the basic solids themselves, where it is
exact. A test can hold a model to its report: `assert(model.check().ok())`.

## Pictures

`solid.sheet()` returns a `Picture`, 1536 by 1024, with six views of the model, and
`picture.save(path)` writes it as a PNG. Two views are in depth, with light, shadows and outlines,
one of them from behind with every part in a color of its own and the parts' names listed in those
colors. The front, side, top and back are flat, over a grid with rulers at one scale, so sizes and
positions can be read off. The sheet is drawn on the CPU straight from the field, on every core,
with no window and no GPU: about 90 ms for a model of 16 solids.

## Triangles

`solid.mesh(detail)` returns a `SolidMesh`: positions, normals, colors and triangles, made by
dual contouring on `detail` cells along the model's longest side. Vertices are placed where the
surface's planes meet, so edges and corners stay sharp. `mesh.volume()`, `area()` and
`loose_edges()` measure a mesh. A ball at 64 cells is 35,580 triangles in 11 ms on one thread, and
its volume is right to four digits.

That mesh is uniform: a flat face gets as many triangles as a curved one. `mesh.simplify(solid,
tolerance)` takes away the triangles the shape does not need. It collapses edges, cheapest first,
and holds every collapse to the solid's own field: the vertex that stays is stepped onto the
surface, and the middle of every triangle and edge it changes must lie within `tolerance` of the
surface. An edge between vertices of different colors stays, so parts keep their outlines. The
mesh stays a closed surface, and `mesh.within` records how far from the solid it was measured to
be.

| Model, meshed at | Triangles | Within 0.05% of its size | 0.2% | 0.8% |
|---|---|---|---|---|
| A fox of 16 solids, 128 cells | 25,020 | 5,488 | 1,488 | 556 |
| A box with rounded edges, 96 cells | 93,468 | 724 | 90 | 22 |
| A ball, 96 cells | 142,572 | 4,324 | 1,068 | 258 |

`solid.levels(count)` returns the model at `count` levels of detail, the finest first, each
allowed four times the distance of the last. Because every level knows its distance from the true
surface, a level can be chosen by how large that distance is on screen, with no numbers tuned by
hand.

`mesh.picture()` draws a mesh on the CPU with its triangles' edges, and `mesh.draw_into(picture,
left, top, size, eye)` draws it into part of a picture, to compare levels side by side.

## The workshop

`game/workshop` shows a model in a window while the code that builds it changes:

```snail
use game/workshop

fn main()
    var shop = workshop("snowman")
    while shop.frame()
        shop.show(snowman(&shop.sculpt))
```

Under `snailc run --hot` ([hot.md](hot.md)) a saved change to `snowman` shows about a tenth of a
second later: the model is built again every frame, and meshed again when it differs, first coarse
and then finer. The window lists what `check` finds. The left mouse button turns the view, the
right one pans and the wheel zooms.

A click on the model picks the point under it and names the part there and the line of the
program that made it. Text typed after a click, ended with Enter, is kept as a note on that point,
which is how someone watching tells the model's author what to change. `snailc hot send` gives an
agent the same window:

| Message | Answer |
|---|---|
| `sheet model.png` | Saves the model's review sheet |
| `report` | The model's measures and problems |
| `click 640 400` | Picks the point there, as a mouse click does (lib/game's own message) |
| `notes`, `notes clear` | The notes left on the model: `'head', made at main.snail:13:27, at (0.078, 0.797, 0.405): make the head a bit bigger` |
| `note make it longer` | Leaves a note on the point picked last |
| `view front` | Turns the view: `front`, `back`, `left`, `right`, `top` or `corner` |
| `wire on`, `wire off` | Draws the mesh's triangles as lines |
| `detail 256` | The cells of the finest mesh |

`snailc hot shot` takes a picture of the window, as of any lib/game window.

## How it works

- **One rule.** A model is flattened into a `Field`: a list of steps for a stack machine, with
  every move, turn and scale folded into the basic solids. Every step keeps one rule: its value
  never changes faster than its point moves. The value at a point is then at most the distance to
  the surface, and everything else stands on that. A ball where the field exceeds its radius holds
  no surface. A ray that steps as far as the field's value cannot pass through a wall. A stretch,
  which would break the rule, is scaled by the least it stretches a length.
- **Pruning.** Inside a ball, a step's value is within the ball's radius of its value at the
  center. When two inputs of a union stay further apart than its blend across a ball, only the
  nearer one matters there, and the other is left out (`Field.pruned`). A `FieldGrid` cuts space
  into blocks, each with the field pruned to what matters in it: in a blended model of 1,000 balls,
  blocks 1/32 of the model's size run 12 of its 1,999 steps. This is the pruning of Barbier,
  Sanchez, Paris, Michel, Lambert, Coeurjolly and Galin's "Lipschitz Pruning" (2025).
- **Parts through blends.** `Field.mix` gives the parts that make the surface at a point, with
  weights that sum to one and change smoothly across a blend. They color the surface, and are the
  weights by which a point will follow its parts when a model is posed.
- **Exact answers where they exist.** Each basic solid knows its distance and its furthest point
  along a direction in closed form, so a model's box, a floating piece's gap and an anchor are
  exact where no blend is involved, and searched for with the field's own bound where one is.
- **A model is data.** A change to a model makes new steps, not new machine code or shaders, so it
  shows as fast as the steps can be meshed.

The basic solids' distances and the smooth minimum are Inigo Quilez's; dual contouring is Ju,
Losasso, Schaefer and Warren's (2002).

## Not yet

- Levels of detail are made (`solid.levels`) but not yet chosen: the workshop and `game/scene3d`
  draw one mesh. Simplifying checks each collapse against the whole field, on one thread: 0.1 s
  for the fox, more for models of many solids.
- Posing and animation: parts that move. An experiment shows the way. An arm of two blended limbs
  was meshed straight and bent by giving each vertex the weights `Field.mix` has for it; at 90
  degrees its elbow was off the true surface by 60% of the arm's radius. Stepping the fifth of the
  vertices near the joint onto the field of the bent arm brought them within 1.5%, with the
  volume restored and no triangle turned over. So one mesh, made once, can follow a pose exactly.
- Materials: colors are one a vertex, so the edge between two parts of a hard union is as jagged as
  the mesh. Surface coordinates for each part, and shading that reads the field, are planned.
- Solids from 2D outlines (extruded, turned on a lathe), and twists and bends.
- An ellipsoid's distance is a lower bound, not exact, away from its surface.
- A sharp corner that passes diagonally through a cell can pinch the mesh there.
- The mesher runs on one thread.
- The workshop draws through `lib/engine`, on Windows only for now. The library itself, with
  sheets and checks, runs on Linux too.
