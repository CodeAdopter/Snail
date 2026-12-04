# The sculpt library

`lib/sculpt` makes 3D models from code. A model is a solid: basic solids joined, cut and blended.
The library keeps the solid as a distance field, a function that says how far any point is from
the surface, and derives everything else from it: the picture a GPU draws straight from the field,
the model's measures, a sheet to review, checks that find a floating or buried part before anyone
looks, triangles for a game, and the bodies a pose moves. Every basic solid's distance is exact,
so thin blades, sharp edges and smooth blends come out as written, at any size.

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
is new and not yet stable; its interfaces will change. `snailc api sculpt` lists every call with
its comment.

## A snowman

```snail
use sculpt

fn snowman(s: *Sculpt) -> Solid
    let white = rgb(245, 245, 250)
    let body = s.sphere(0.5).move(Vec3(0.0, 0.5, 0.0)).part("body", white)
    let head = s.sphere(0.3).on(body.top(), sink: 0.1).part("head", white)
    let nose = s.cone(0.05, 0.3).on(head.front(), sink: 0.02).part("nose", rgb(240, 130, 40))
    let shoulder = body.surface(Vec3(1.0, 0.4, 0.0))
    let arm = s.capsule(shoulder.sink(0.05), shoulder.lift(0.4) + Vec3(0.0, 0.2, 0.0), 0.03)
        .part("arms", rgb(90, 60, 40))
        .mirror()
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
  size 1.731 x 1.500 x 1.080, from (-0.866, 0.000, -0.500) to (0.866, 1.500, 0.580)
  volume 0.635, lowest point y = 0.000 (of 'body')
  'body': 1.01 x 0.98 x 1.01, x -0.51 to 0.51, y -0.01 to 0.97, z -0.51 to 0.50
  'head': 0.61 x 0.54 x 0.61, x -0.31 to 0.31, y 0.96 to 1.51, z -0.31 to 0.31
  'nose': 0.10 x 0.10 x 0.29, x -0.05 to 0.05, y 1.15 to 1.25, z 0.29 to 0.58
  'arms': 1.74 x 0.40 x 0.07, x -0.87 to 0.87, y 0.67 to 1.07, z -0.04 to 0.03
  no problems found (gaps narrower than 0.0071 are not seen)
```

## Conventions

- `+y` is up and a model faces `+z`. Its own left is `+x`, as glTF has it, so `+x` is on the
  right of a picture taken from the front, and `left()` is the `+x` side.
- Lengths are whatever the model says they are. Sizes are from side to side (a box's `size`, a
  cylinder's `height`, a torus's `thickness`), except where a call says radius. Angles are degrees.
- A direction is any `Vec3` (`Vec3(0.0, 1.0, 0.5)`, `Vec3.up()`, `-direction`); it need not be a
  unit vector. Directions and axes are the workspace's own, never a solid's.
- Colors are lib/math's `Color`: `rgb(240, 130, 40)`, or `Color(1.0, 0.5, 0.2, 1.0)`.
- One `Sculpt` holds one model: its parts are the workspace's. Build a second model in a second
  `Sculpt`, or after `s.clear()`.

## Solids

A `Sculpt` is the workspace solids are made in, and a `Solid` is a handle to one of them. A solid
never changes: every operation returns a new one, so a solid can be used in several places.

Every solid has a frame, its own origin and y axis, which it turns and scales about and stands
along:

| Call | The solid | Its origin |
|---|---|---|
| `s.sphere(radius: f32)` | A ball | Its middle |
| `s.box(size: Vec3, round: f32 = 0.0)` | A box `size` from side to side, its edges rounded by `round` | Its middle |
| `s.ellipsoid(size: Vec3)` | An egg or a lens `size` from side to side, its distance exact however long or flat | Its middle |
| `s.cylinder(radius, height, round = 0.0)` | A cylinder along y, `height` from end to end | Its middle |
| `s.cone(radius, height, top_radius = 0.0)` | A cone along y, `radius` at the bottom | Its middle, half way up |
| `s.torus(radius, thickness)` | A ring around the y axis: a tube `thickness` across on a circle of `radius` | Its middle |
| `s.capsule(from: Vec3, to: Vec3, radius, end_radius = radius)` | A round limb between two points | `from`; its y axis points to `to` |
| `s.tube(points: []Vec3, radius, end_radius = radius)` | A bent limb through the points, its bends rounded | The first point, its y axis along the first run, so `on` stands that run up from a surface, as a horn grows; make a tube that lies along a surface, such as a coiled rope, with its points where they go, or place it with `at` |
| `s.ribbon(points: []Vec3, width, end_width = width, thickness = a tenth of the width, across)` | A flat strip through the points, tapering from one width to the other: a blade of grass, a leaf, a strap. Its width lies along `across`, level and square to its run when left out. Its distance is exact however thin it is, where a squashed capsule's falls short | The first point |
| `s.slab(outline: []Vec2, thickness, round = 0.0)` | A 2D outline of the xy plane, x right and y up, made `thickness` thick along z: a leaf, a gear, a sign, a letter. The outline closes from its last point to its first, may run either way round, and must not cross itself; `round` rounds the edges of its faces | Where its points are measured from |
| `s.lathe(outline: []Vec2)` | The solid an outline sweeps turning around the y axis: a vase, a bottle, a bowl, a chess piece. Each point is (distance from the axis, height); an outline that starts and ends on the axis is solid, one that does not is a ring | On the axis, where its points are measured from |
| `s.nothing()` | No solid: what a union in a loop starts from, as a `var all: Solid` does | |
| `s.all(solids: []Solid, blend = 0.0)` | The solids as one | The first solid's |

All but `capsule`, `tube` and `ribbon` are made around the workspace's origin and then moved.
Every one has an exact distance, which checks and drawing rely on: a flat shape squashed out of a
round one with `stretch` has distances that fall short by the squash, so make it a `ribbon` or a
`slab`.

| Call | Gives |
|---|---|
| `a.union(b, blend = 0.0)`, `a + b` | Both as one. With `blend`, they melt into each other over that distance, and the surface between them swells by up to a quarter of it |
| `a.subtract(b, blend = 0.0)`, `a - b` | `a` with `b` cut out. The walls of the cut are of `b`'s part and color when it has one |
| `a.intersect(b, blend = 0.0)`, `a & b` | What both share |
| `a.move(by: Vec3)` | Moved; its origin moves with it |
| `a.at(point: Vec3)` | Moved so its origin is at `point`, not turned |
| `a.turn(axis: Vec3, degrees)` | Turned about its own origin around a workspace direction, right-handed: counterclockwise seen from the tip of `axis` |
| `a.aim(direction: Vec3)` | Turned about its origin, the shortest way, so its y axis points along `direction` |
| `a.scale(factor)`, `a.stretch(factors: Vec3)` | Scaled about its own origin |
| `a.pivot(point: Vec3)` | The same solid with its origin set to `point`: what it turns about from then on, as a door about its hinge |
| `s.scatter(solids, spacing, counts: [3]int, jitter = 0.3, turn = true, smallest = 1.0, largest = 1.0, seed = 1)` | Copies over a grid of cells `spacing` apart, `counts` along x, y and z around the origin: in each cell one of `solids` picked at random, the point at its origin moved from the cell's middle by up to `jitter` of the cell, turned at random around y when `turn`, scaled between `smallest` and `largest`. A meadow of tufts, a forest, a scree of stones. A point of the model runs only the copies in and next to its cell, so a thousand copies draw about as fast as a few; each copy must stay inside its cell, and the call says by how much one would not |
| `s.repeat(solid, spacing, counts)` | The same solid over a grid of cells, unmoved: posts, bricks, windows. A `scatter` without the chance |
| `a.mirror(normal = +x, through = origin)` | The solid with its mirror image across a plane of the workspace: x = 0 unless given |
| `a.flipped(normal, through)` | The mirror image alone |
| `a.ring(count, axis = +y, through = origin)` | `count` copies turned evenly around a line of the workspace |
| `a.row(count, step: Vec3)` | `count` copies, each `step` from the last |
| `a.grow(by)`, `a.shell(thickness)` | The surface moved out (or in), or the solid hollowed to a wall `thickness` thick inside its surface, which stays where it was |
| `a.cut_below(height = 0.0)` | Everything below `height` cut away: a flat base |
| `a.part(name: str, color: Color)` | The solid as a named, colored part. Solids given the same name are one part. Where a named solid is named again, its own name holds |
| `a.bare()` | The solid without its parts: the part it is given next names all of it |

A combined solid keeps the frame of its first solid.

## Placing by anchors

An `Anchor` is a point of a solid's surface (`position`) with the unit direction the surface faces
there (`normal`). Models are placed by anchors, so a change to one solid carries what stands on it.

| Call | The anchor |
|---|---|
| `a.top()`, `bottom()`, `left()`, `right()`, `front()`, `back()` | The solid's furthest point up, down, to `+x`, `-x`, `+z` and `-z`. Where a whole face is furthest, as on a box, its point in line with the solid's middle |
| `a.surface(direction: Vec3)` | Where the line from the middle of the solid's box along `direction` leaves the solid |
| `a.top_at(x, z)`, `a.bottom_at(x, z)` | On top of the solid, or on its underside, straight above the ground point: where a leg meets a body |
| `a.cast(from: Vec3, toward: Vec3)` | Where a ray first meets the solid |
| `a.side(share, toward: Vec3)` | On the side of a capsule, tube or ribbon, `share` of the way along it, following its bends, facing `toward`: a branch's root on a trunk, a leaf on a bent stem |
| `a.tip()` | At the very end of a capsule or tube |
| `anchor.shift(right, up)` | The anchor slid along the surface, for someone facing it from outside: `torso.front().shift(0.4, 0.45)` is a chest's upper corner. On a surface that faces mostly up, right is `+x` and up is `-z`, as in a picture taken from above |
| `anchor.sunk(by)`, `anchor.lifted(by)` | The anchor moved under or off the surface: the floor of a hole that deep |

| Call | Gives |
|---|---|
| `b.on(anchor, lift = 0.0, sink = 0.0, roll = 0.0, lean = 0.0, toward = +z)` | `b` standing on the anchor: its y axis along the way the surface faces, its base (its lowest point along that axis) on the anchor's point. `sink` lowers it into the surface: a capsule sunk by its radius grows out of it, a ball sunk by its radius is a dome. It is turned the shortest way, so a flat solid (a slab, a ribbon) keeps facing as near as it can to how it was made: `roll` turns it about the anchor's direction to face where it should, and `lean` tips it about the anchor's point toward `toward`, as a hat is tipped, both in degrees |
| `a.patch(anchor, width, height, roll = 0.0, round)` | A patch of `a`'s own skin at the anchor, raised a little, following the surface however it curves: a spot, a badge, a panel. It has no part: name it and join it to the model. Each patch holds a copy of `a`, so take patches of the skin, not of a finished model |
| `b.at(anchor.position)` | `b` with its origin on the point, not turned |
| `anchor.lift(by)`, `anchor.sink(by)` | The point `by` outside or inside the surface, along the way it faces: `s.capsule(hip.sink(0.05), foot, 0.1)` starts a leg inside the body. A point straight under an anchor is `anchor.position - Vec3(0.0, by, 0.0)` |
| `a.drill(anchor, radius, depth)` | `a` with a round hole cut straight in at the anchor |
| `a.stroke(from: Anchor, to: Anchor, width, pieces = 8)` | A round line `width` across lying on `a`'s surface between two of its anchors, walked over the outside of it (so on a hollow solid it stays on the outer wall) in `pieces` runs of even length: subtract it for a mouth or a groove, join it for a seam, a keel or a ridge |
| `a.recess(anchor, width, height, depth, round = 0.0)` | `a` with a box-shaped hollow cut straight in |
| `a.end()`, `a.along(share)`, `a.axis()` | A capsule's, tube's or ribbon's far end, the point `share` of the way along it by its length, following its bends, and the way its y axis points, each a `Vec3` |
| `a.grounded(height = 0.0)` | Moved straight up or down so its lowest point is at `height` |
| `a.bounds()`, `a.size()`, `a.center()` | The smallest box around the solid (an `Aabb` with `min` and `max`), its size and its middle |

## Checks

`solid.check(detail = 64, pose = null, hide = [])` returns a `ModelReport`, found on a grid of
`detail` blocks along each side of the model's box: the model's `parts`, `solids` (basic solids,
with the copies `mirror`, `ring` and `row` make), `pieces`, `box`, `volume`, the part its `lowest` point
belongs to, a `PartMeasure` for each part, and its `findings`. `report.print_all(name)` prints
them, each problem on a line that starts with the file and line of the program that made the
solid, as a compiler's error does:

```text
robot: 4 parts, 4 solids, in 2 pieces
  size 1.000 x 1.000 x 1.030, from (-0.500, -0.500, -0.500) to (0.500, 0.500, 0.530)
  volume 0.978, lowest point y = -0.500 (of 'head')
  'head': 1.00 x 1.00 x 1.01, x -0.50 to 0.50, y -0.50 to 0.50, z -0.50 to 0.50
  'sockets': 0.41 x 0.41 x 0.21, x -0.20 to 0.20, y -0.20 to 0.20, z 0.29 to 0.50
  'eyes': 0.17 x 0.17 x 0.17, x -0.08 to 0.08, y -0.08 to 0.08, z 0.37 to 0.53
  'button': never shows
  problem: main.snail:7:63: 'eyes' floats: it is 0.070 from 'sockets'; moving it by (0.000, 0.000, -0.070) closes the gap
  problem: main.snail:8:27: this sphere of 'button' never shows: it is buried in the model or cut away
```

- **A piece that floats** is joined to nothing. The finding names its part, the part whose surface
  is nearest to it, the distance between them, and the move that closes the gap.
- **A solid that never shows** shapes the surface nowhere: it is buried, or cut away.
- **A cut that cuts nothing** does not reach the model.
- **A solid stretched four times more one way than another** has distances that fall that many
  times short, so checks see pieces that are not there and drawing slows: the finding names a
  `ribbon` or a `slab` for a flat shape, and an `ellipsoid` for a squashed ball.

A part's line gives the box around what shows of it on the model's surface, to the nearest cell,
so a part made by an intersection or half buried in another is measured as it is seen; a part
none of which shows is listed as `never shows`. Pieces are found on a grid, so a gap narrower than
a cell (`report.cell`) is not seen, and the volume is right to about two digits. A solid thinner
than a cell, such as a blade of grass, is still one piece: a cell it passes through far from the
cell's middle is looked into at a quarter of its width. Only the twelve largest floating pieces
are measured and reported one by one; one more finding counts the rest. A problem is at the line that named the part, or made the solid when it has no part: a
solid made in a helper function is reported at the helper's line. A test can hold a model to its
report: `assert(model.check().ok())`. `model.check(hide: ["leaves"])` leaves parts out, as a sheet
can, and checks the rest alone: what floats among a tree's branches once its leaves are gone. A
part left out has the line `left out`.

What a check cannot know is what was meant: two legs that have melted into one, or a model that
dips under the ground, are valid solids. The report's lines for the parts and its lowest point
are there to read those off, and `model.gap("hat", "head")` says how far apart two parts' surfaces
are, 0 where they touch and, where they overlap, minus how deep the first goes into the second
(a hat sunk 0.02 into a head is -0.02), so a test can hold a model to what it means:
`assert(model.gap("hat", "head") <= 0.0)`.

## Pictures

`solid.sheet()` returns a `Picture`, 1536 by 1024, with six views of the model, and
`picture.save(path)` writes it as a PNG. Two views are in depth, with light, shadows and outlines:
one from the front right, and one from the front left with every part in a color of its own and
the parts' names listed beside those colors. The front, side, top and back are flat, over a grid
with rulers at one scale, so sizes and positions can be read off. The sheet is drawn on the CPU
straight from the field, on every core, with no window and no GPU: about 90 ms for a model of 16
solids.

`solid.sheet(focus: "head")` closes every view in on one part, still drawn with the model around
it, for what is too small to judge on the whole sheet, and `solid.sheet(hide: ["hat"])` leaves
parts out of the picture, to see what they cover. A part placed more than once, as by `mirror`,
`row` or `ring`, has copies numbered from 0 in the order they are made: `solid.part_copies("ear")`
counts them and `solid.sheet(focus: "ear", copy: 1)` closes in on one.

## Triangles

`solid.mesh(detail)` returns a `SolidMesh`: positions, normals, colors and triangles, made by
dual contouring on `detail` cells along the model's longest side, rounded up to four times a power
of two (64, 128, 256, 512), on every core. Vertices are placed where the
surface's planes meet, so edges and corners stay sharp. `mesh.volume()`, `area()` and
`loose_edges()` measure a mesh. A ball at 64 cells is 35,580 triangles, and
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

### In a game

A model is made as a field, in the workshop, and a game draws it as triangles, which cost a
fraction of what drawing the field does, and asks the field about collisions:

```snail
use game
use game/sculpted

fn boulder(s: *Sculpt) -> Solid
    let body = s.ellipsoid(Vec3(1.2, 0.8, 1.0)).part("rock", rgb(130, 120, 110))
    return body.union(s.sphere(0.3).move(Vec3(0.4, 0.3, 0.2)).part("rock"), blend: 0.1)

fn main()
    var win = window("Rocks", 1280, 720)
    let scene = win.scene3d()
    var rock = scene.live_sculpted(boulder, name: "rock")
    var spots: [..]Mat4
    for i in 0..20: spots.push(Mat4.translation(Vec3((i - 10) as f32 * 3.0, 0.0, -i as f32 * 4.0)))
    var props: ColliderSet
    for spot in spots: props.add(rock.collider(), spot)
    var ball = Vec3(0.0, 3.0, 0.0)
    scene.camera.position = Vec3(0.0, 2.0, 6.0)
    scene.camera.look_at(Vec3(0.0, 0.0, 0.0))
    while win.frame()
        ball = props.push_out(ball - Vec3(0.0, 0.02, 0.0), 0.2)
        for spot in spots: scene.draw_live(&rock, spot)
        scene.show()
```

- `scene.live_sculpted(model_fn, name: "rock")` returns a `LiveSculpted`: the model, its meshes
  and, once `collider()` asks for it, its collider, made again whenever a change comes in under
  `snailc run --hot`, so a model saved shows in the running game at once, as in the workshop. It
  owns its workspace and frees what it made before. It is made where the game keeps it, the first
  time `scene.draw_live(&live, place)`, `live.collider()` or `live.refresh()` asks; keep it in a
  `var` of its own, since its solids and its collider's places point into it. `refresh()` returns
  true when it made the model again, for a game that laid things out from its shape. `live.model`
  is its `SculptedModel` once made.
- A window that draws live models answers `snailc hot send "report"` with each one's parts, size,
  lowest point and the problems its check finds (or `"report rock"` for one), and `"sheet
  rock.png rock cap"` with a review sheet of the model named rock closed in on its part "cap", as
  the workshop answers them. `live_report(name)` gives the same text to the program.

- `scene.sculpted(shape, levels = 4, detail = 128)` returns a `SculptedModel`: the model meshed at levels of detail
  (`solid.levels`) and sends them to the GPU. `scene.draw_sculpted(&model, place, color)` draws
  the coarsest level whose measured distance from the true surface covers at most half a pixel
  where the model comes nearest the camera, and returns the level it drew, 0 the finest: a model
  far away costs a few hundred triangles, with no distances tuned by hand.
  `scene.draw_sculpted_all(&model, places)` draws a copy at each of a list of places, each at the
  level its own size needs: grass tufts or fence posts in one call. `model.bodies[0]`'s
  `triangles` and `within` give each level's triangles and distance. `scene.solid(shape, detail)`
  is one mesh, as fine as it was made.
- A part's look shows: its shine, metal and glow go to a material of the engine's own for each
  look, and its pattern is laid pixel by pixel by that material's shader (shaders/sculpted.hlsl,
  the field view's patterns), in the space the part was named in, so a checked slab of twelve
  triangles shows every check. A level is one mesh for each look and part space among its parts.
  Glossy and metal surfaces mirror the sky and the ground. Sharp edges stay sharp in the light
  (`SolidMesh.with_creases`). The meshes cast into the renderer's first sun shadow map and take
  its shadow when the game turns it on with `scene.sun(box)`, as the game's own meshes drawn with
  `scene.draw` do. `scene.draw_look(mesh, place, color, look)` draws a game's own mesh in any
  look, shining, glowing or patterned as a part of that look draws, see-through when the color's
  alpha is below 1; `scene.material_for(look, color)` is its material, for
  `renderer.draw_with`. A glow shows a halo when the game turns bloom on
  (`scene.renderer.bloom_levels = 5`). `solid.mesh` and
  `solid.levels` still lay patterns into the vertex colors, for pictures drawn on the CPU;
  `field_levels(..., plain: true)` leaves them to a shader.
- A model with joints is meshed a body at a time (`solid.body_fields()`), each rigid, and
  `scene.draw_sculpted(&model, place, pose: &pose)` places each body by the same `Pose` the
  workshop plays it with. A model whose joints blend into the rest, as an upper arm into a
  forearm, is instead meshed whole as made and bends smoothly (sculpt/skin): each vertex follows
  the bodies whose surfaces are within the blend of its nearest, weighted by how near they are,
  and those following more than one are settled back onto the posed surface each frame, which
  keeps a bent elbow within 0.3% of its true surface. Its patterns stay in its vertices' colors,
  which move with them. An arm of 2,000 vertices takes 0.07 ms a frame to bend.
- A scatter's solids are meshed once each, in a copy's own space, and each copy is drawn as an
  instance of one of them, placed as the field places it and at its own level of detail, so a
  meadow of 1,600 tufts sends a few meshes to the GPU.
- Ribbons thinner than a cell and a half of the `detail` they are meshed at, such as blades of
  grass a fraction of a millimeter thick, are left out of the field's mesh and meshed as flat
  strips (sculpt/strips): each piece a tapering band on either face, joined edge to edge with the
  next, rounded where the ribbon ends, in its part's color and pattern. A tuft of 16 blades is
  320 triangles at every level. Any other solid thinner than a cell breaks up: mesh it at a finer
  `detail`.
- `scene.sculpted` is `make_sculpted(shape, levels, detail)`, which meshes on the CPU and can run
  on a thread of its own on a workspace of its own (`Sculpt.copy`), then
  `scene.send_sculpted(&model)`, which sends the meshes and makes the looks' materials: a game can
  mesh its models behind a loading screen.
- The meshes are kept between runs, under each body's key (`Field.key`), in SDL's folder for this
  user's Snail data, so a model meshed once loads in a moment after, and a hot reset that calls
  `sculpted` again finds them; any change to a model meshes it again.
  `keep_sculpted_meshes_in(folder)` keeps them elsewhere, and `"-"` keeps none.
- Measured at 1280 by 800 on an RTX-class GPU: a meadow 12 meters across of 1,600 tufts of 16
  ribbon blades, seen from a person's height, draws in 0.43 ms a frame as meshes, 420,000
  triangles, against 20 ms drawn as a field. Meshing it takes 2.8 s in a release build the first
  time; reading the meshes back, a few tens of milliseconds.
- A walking character stays on the ground with a ray down and a push out: each frame, move it,
  set its height from `ground.ray(at + Vec3(0.0, 2.0, 0.0), Vec3(0.0, -1.0, 0.0), 4.0)` where the
  ray lands, then `at = props.push_out(at + Vec3(0.0, radius, 0.0), radius) - Vec3(0.0, radius,
  0.0)` keeps a ball around its waist out of walls and props; ramps and steps come for free.
- `solid.collider(detail = 64)` returns a `SolidCollider`: the field over a grid whose blocks hold
  the few solids near them, so a point near the surface runs those few. `place(m)` puts it in
  the world (moved, turned, scaled alike along every axis), and then, in world space,
  `distance(p)` (below 0 inside), `normal(p)`, `ray(origin, direction, reach)` (how far to the
  surface, or -1), `touches(center, radius)` and `push_out(center, radius)` (where a ball sunk
  into the solid rests against it, pushed out of each face it is in) answer exactly, however the
  model curves. The questions only read, so a loop's copy or a `let` may ask them.
- A prop placed several times shares one collider: `collider.placed(place)` is a
  `PlacedCollider`, one more place of it with the same questions, and a `ColliderSet` holds the
  places of many colliders (`set.add(&collider, place)`) and answers `distance(p)` (the nearest
  surface), `nearest(p)` (which place), `touching(center, radius)`, `touches`, `push_out` (out of
  every place it sinks into) and `ray` for all of them at once, passing over the places whose
  bounding ball is out of reach. The collider must outlive its places; one made again in place, as
  a live model's is, is followed by them.

## The workshop

`game/workshop` shows a model in a window while the code that builds it changes:

```snail
use game/workshop

fn main()
    var shop = workshop("snowman")
    while shop.frame()
        shop.show(snowman)
```

The window draws the model straight from its field on the GPU (`game/field_view`): no triangles,
so thin blades, sharp edges and smooth blends show as the field has them, with soft shadows and a
floor ruled every tenth of the model's size. `show` takes the function that builds the model and
calls it the first time and again whenever the program's code changes (`hot_changes()`), so under
`snailc run --hot` ([hot.md](hot.md)) a saved change to `snowman` shows a moment later. A model
that depends on a value the program changes as it runs asks for a new build with
`shop.rebuild()`. The GPU draws only when the model or the view changes, at half the size and
without shadows while the view moves, so a window left alone costs next to nothing.

Each new model is checked on a thread of its own, and the window lists what `check` finds, with an
orange marker at each problem. The left mouse button turns the view, the right one pans, the wheel
zooms and the arrow keys turn it too; F frames the model again, and Tab shows each part in a flat
color of its own.

A click on the model picks the point under it and names the part there and the line of the
program that made it. Text typed after a click, ended with Enter, is kept as a note on that point,
which is how someone watching tells the model's author what to change. `snailc hot send` gives an
agent the same window:

| Message | Answer |
|---|---|
| `sheet model.png`, `sheet model.png head` | Saves the model's review sheet, or a close-up of a part |
| `report` | The model's measures and problems |
| `click 640 400` | Picks the point there, as a mouse click does (lib/game's own message) |
| `notes`, `notes clear` | The notes left on the model: `'head', made at main.snail:13:27, at (0.078, 0.797, 0.405): make the head a bit bigger` |
| `note make it longer` | Leaves a note on the point picked last |
| `view front` | Turns the view: `front`, `back`, `left`, `right`, `top` or `corner` |
| `style parts`, `style lit` | Draws each part in its own flat color, or lit again |
| `style mesh` | Draws the model as a game draws it (`game/sculpted`): meshes made on a thread, at the level of detail the view needs, posed as it plays, with the level and its triangles on screen |
| `detail 64` | The blocks a side of the grid the model is drawn from: 16, 32, 64 or 128, the default |
| `hold Left 30` | Turns the view for 30 frames, as holding the arrow key does (lib/game's own message) |

`snailc hot shot` takes a picture of the window, as of any lib/game window.

## Moving models

A model moves by its joints. `solid.joint(name, pivot)` makes a solid a rigid piece that a `Pose`
turns about `pivot` and moves, with everything in it: a joint inside a joint moves with it, as a
hand with its arm, and a mirrored copy of a joint is the same joint, posed as a mirror image.

```snail
use game/workshop

fn arm(s: *Sculpt) -> Solid
    let shoulder = Vec3(0.0, 1.0, 0.0)
    let elbow = Vec3(0.4, 1.0, 0.0)
    let forearm = s.capsule(elbow, Vec3(0.8, 1.0, 0.0), 0.05).part("forearm").joint("elbow", elbow)
    let upper = (s.capsule(shoulder, elbow, 0.06).part("upper arm") + forearm).joint("shoulder", shoulder)
    return s.box(Vec3(0.2, 1.0, 0.2)).move(Vec3(0.0, 0.5, 0.0)).part("post") + upper

fn wave(pose: *Pose, t: f32)
    pose.turn("shoulder", Vec3(0.0, 0.0, 1.0), 40.0 + swing(t, 2.0) * 20.0)
    pose.turn("elbow", Vec3(0.0, 0.0, 1.0), 30.0 + swing(t, 1.0) * 30.0)

fn main()
    var shop = workshop("arm")
    while shop.frame()
        shop.play(arm, wave)
```

- A pose is a plain value: `var pose: Pose`, filled by `turn` and `move`, emptied by
  `pose.clear()` and freed by `pose.free_all()`.
- A mirrored copy of a joint is the same joint, posed as a mirror image: both arms swing forward
  together. For a walk, where the left arm swings forward as the right swings back, give each side
  a joint of its own: make the arm in a helper that takes the side and names the joint
  `"left arm"` or `"right arm"`.
- `pose.turn(name, axis, degrees)` turns a joint about its pivot along the axes of the space it
  was made in, after any turn it has; `pose.move(name, by)` moves it. A joint the pose does not
  name stays as made. `swing(t, period)` is a sine: 0 at `t` 0, 1 a quarter of `period` later,
  back through 0 to -1, and round again every `period` seconds.
- `shop.play(model, move)` builds the model when the code changes, as `show` does, and calls
  `move` at every frame with the time in seconds. Space plays and pauses; `snailc hot send` takes
  `play`, `pause`, `time 1.5` (that moment, paused) and `speed 0.5`.
- `model.check(64, &pose)` and `model.sheet(64, "", &pose)` check and draw the model posed (64 is
  the default detail: the blocks along each side of the grid they work on), so a
  pose that pulls a piece off is a floating piece; `Field.of(solid, &pose)` is its field. A pose
  keeps its own copy of each joint's name.
- `solid.bodies()` packs the model for a GPU as bodies, one for the model and one for each joint,
  each over a pruned grid of its own in the joint's space with a ball around it, so a new pose
  sends only the joints' places and a point of a body runs only the steps of its block. The shader
  joins the bodies point by point and skips a body whose ball is too far away to matter. A
  joint is joined to the rest by `+` or `union`, blended or not; one cut, intersected, grown or
  shelled poses in a field but cannot be drawn as bodies.

## Looks and styles

A part's surface has a look as well as a color, given as the part is named:

```snail
use sculpt

fn beetle(s: *Sculpt) -> Solid
    let shell = s.ellipsoid(Vec3(0.6, 0.35, 0.9)).cut_below(0.0)
        .part("shell", rgb(40, 120, 60), look: spots(rgb(20, 30, 20), 0.08).shine(0.15))
    let eyes = s.sphere(0.05).on(shell.front().shift(0.12, 0.05), sink: 0.03).mirror()
        .part("eyes", rgb(255, 220, 120), look: glow(1.5))
    let legs = s.capsule(Vec3(0.25, 0.05, 0.1), Vec3(0.45, 0.0, 0.2), 0.02).ring(3, Vec3.up()).mirror()
        .part("legs", rgb(90, 95, 105), look: metal(0.3))
    return shell + eyes + legs

fn main()
    var s: Sculpt
    let model = beetle(&s)
    print("{s.parts.len} parts, the shell {s.parts[0].look.rough:.2} rough")
```

```text
3 parts, the shell 0.15 rough
```

| Call | The look |
|---|---|
| `Look(rough: 0.6, metal: 0.0, glow: 0.0, pattern: Plain, pattern_color, size)` | How rough (0 like glass, 1 like chalk), how metallic, how much light of its own, and a pattern in a second color whose features are `size` long |
| `matte()`, `glossy()`, `metal(rough = 0.3)`, `glow(amount = 1.0)` | Dull; shiny; a metal, which mirrors its surroundings in its own color; light of its own |
| `stripes(color, width)`, `spots(color, size)`, `checks(color, size)`, `speckles(color, size)` | Bands across y; scattered round spots; a checkerboard; fine mottling, as of stone, soil or skin |
| `look.shine(rough)`, `look.glowing(amount)` | The look with that roughness, or that glow |

A part keeps the look it was first named with. A pattern is laid in the space where the part was
named: whatever moves, turns, scales or poses the solid after `.part(...)` carries the pattern with
it, and what was done before does not. Stripes run across y, so for grain along a plank, name the
plank standing on its edge and lay it flat after:
`s.box(Vec3(1.4, 0.24, 0.035)).part("seat", wood, look: stripes(grain, 0.04)).turn(Vec3(1.0, 0.0, 0.0), 90.0)`.
Looks show where the model is drawn on the GPU, in the
workshop. Review sheets show a part's pattern too, the same spots in the same places, from the
hash the shader uses, but not its shine, metal or glow; a report's line for a part says its look
in words: `'shell': ...; glossy, spots of rgb(20, 30, 20) 0.080 across`.

The workshop draws the whole model in one of five styles, which Tab steps through and `snailc hot
send "style toon"` sets: `lit`, in light and shadow with each part's look; `parts`, each part in
its flat color, to see where one ends; `toon`, in flat bands of light with ink outlines; `clay`,
all of it in one clay, to judge its form alone; and `mesh`, as a game draws it, from the meshes
`game/sculpted` makes, with the level of detail drawn and its triangles on screen.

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
  Sanchez, Paris, Michel, Lambert, Coeurjolly and Galin's "Lipschitz Pruning" (2025). Pruned to one
  small cell at the surface, what is left is exactly the solids that shape the surface there,
  which is how a check knows a buried solid and what a floating piece is made of.
- **Parts through blends.** `Field.mix` gives the parts that make the surface at a point, with
  weights that sum to one and change smoothly across a blend. They color the surface, and are the
  weights by which a point will follow its parts when a model is posed.
- **Exact answers where they exist.** Each basic solid knows its distance and its furthest point
  along a direction in closed form, so a model's box and an anchor are exact where no blend is
  involved, and searched for with the field's own bound where one is.
- **A model is data.** A change to a model makes new steps, not new machine code or shaders, so it
  shows as fast as the steps can be meshed.

The basic solids' distances and the smooth minimum are Inigo Quilez's; dual contouring is Ju,
Losasso, Schaefer and Warren's (2002); the quadric error of a collapse is Garland and Heckbert's
(1997).

## How it was tried

Three agents that had never seen the library were each given this page and the language's guide,
and asked for a model: a tree with branches and a hollow, an elephant, a toy robot. All three had
a recognizable model on their first build and a finished one within six rounds of looking at the
sheet and changing the code. Of their 24 builds, two failed to compile, both on a sum wrapped
after a `+`, which the language now accepts. Their reports are why `on` places a solid by its
base, why parts merge by name, and why there are `tube`, `side`, `tip`, `shift`, `drill`,
`recess`, `row`, `pivot`, `nothing`, per-part lines in the report and close-ups in the sheet.

A fourth agent then modeled a giraffe in a top hat from the changed library and its guide: five
builds, none failed, and four rounds of looking. It found that `top()` of a tilted egg was not its
highest point, and asked for what became `patch`, `lean` and a part's line that measures what
shows.

## Not yet

- Making levels of detail checks each collapse against the whole field, a thread for each body
  and each scatter's solid: 0.1 s a level for the fox, more for models of many solids, the first
  time a model is meshed.
- A solid other than a ribbon a cell or two thick, such as a thin slab or a tube of a strand,
  stops simplifying early: meshed as a tube a few vertices around, no edge of it can collapse
  without joining its faces. A strip is drawn without a blend into what it is joined to.
- In the field view a joint's bodies stay rigid, joined by their blend as posed; meshes in a game
  bend smoothly (sculpt/skin), but by linear skinning settled onto the surface, not by the field
  itself.
- A field drawn among a game's meshes, with the depth they share; and the field's soft shadows on
  the meshes.
- A sheet shows patterns, not shine, metal or glow. A mesh drawn on the CPU (`mesh.picture()`)
  has its patterns only at its vertices, and so does a model that bends at its joints in a game:
  close up, its pattern's edges are ragged and a blend between parts of different colors can
  streak. Laying its patterns pixel by pixel would need each vertex's place as made beside its
  place as posed, which the engine's vertices have no room for.
- That two parts touch or stay apart is measured by `gap`, not yet checked.
- Twists and bends.
- A scatter inside a model with joints draws as a game's meshes, its copies moving with their
  body, but not in the field view (`solid.bodies()`), and a model with a scatter does not bend
  smoothly at its joints; a joint inside a scattered solid is not posed.
- Copies far away still run their full steps; a coarse field of distances for them (a texture the
  GPU filters) would draw a meadow seen to the horizon several times faster.
- Packing a model of a thousand solids for the workshop takes a quarter of a second in a release
  build, longer in a hot window's debug build; the window shows the model before it meanwhile.
- A sharp corner that passes diagonally through a cell can pinch the mesh there.
- The workshop draws through `lib/engine`, on Windows only for now. The library itself, with
  sheets and checks, runs on Linux too.
