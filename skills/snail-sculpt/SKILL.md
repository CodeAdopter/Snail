---
name: snail-sculpt
description: Make 3D models in Snail with lib/sculpt, from code - basic solids and outlines (lathe, slab, tube, ribbon) made into triangle meshes, joined and cut, placed by anchors on each other, smoothed, roughened or faceted, checked for floating or buried parts, and looked at as review sheets (PNG) or in a live window (game/workshop); games draw the same meshes. Use when a Snail project mounts sculpt, uses game/workshop or game/sculpted, or a 3D model, character, prop or shape is asked for in Snail. Read the snail skill first for the language.
---

# 3D models in Snail

`lib/sculpt` builds a model from basic solids and tells you, in text and pictures, what you built.
Every solid is made into triangles, as finely as its size needs, in milliseconds, and a game draws
those same triangles. You do not see the model while you write it, so work in a loop: build, read
the report, look at the sheet, change the code. The language is in `snailc guide`; the full
reference is `docs/sculpt.md` (`snailc docs sculpt`), and `snailc api sculpt solid` and
`snailc api sculpt anchor` list the calls with their comments. Helper functions of a model are
global names: declare them `private fn`.

```toml
main = "main.snail"
libs = ["sculpt"]
```

## A model, its report and its sheet

```snail
use sculpt

fn lamp(s: *Sculpt, shade_lift: f32) -> Solid
    let brass = rgb(200, 160, 70)
    let foot = s.cylinder(0.3, 0.06, 0.02).grounded().part("foot", brass)
    let stem_top = Vec3(0.0, 1.0, 0.0)                          # a point: a capsule runs from one point to another
    let stem = s.capsule(foot.top().sink(0.02), stem_top, 0.03).part("stem", brass)
    let shade = s.cone(0.35, 0.3, 0.15)
        .shell(0.02)
        .on(stem.tip(), lift: shade_lift)
        .part("shade", rgb(240, 230, 200))
    return foot + stem + shade

fn main()
    var s: Sculpt
    var broken = lamp(&s, 0.1).check()
    print("{broken.pieces} pieces")
    for ref finding in broken.findings: print(str(finding.text))

    var s2: Sculpt
    let model = lamp(&s2, -0.15)
    var report = model.check()
    print("{report.pieces} piece, {report.findings.len} problems, lowest part '{report.lowest}'")
    var sheet = model.sheet()
    sheet.save("lamp.png")
```

```text
2 pieces
'shade' floats: it is 0.100 from 'stem'; moving it by (0.000, -0.100, 0.000) closes the gap
1 piece, 0 problems, lowest part 'foot'
```

- `report.print_all("lamp")` prints the size of the model, its triangles, a line for each part with
  its box, and every problem at the line of your program that made the solid. Read the parts'
  lines: a check finds what floats, is buried, cuts nothing or is left open (cracks), but not a
  leg twice too thin or two legs melted into one.
- The sheet is a PNG, 1536 by 1024: look at it with your image tool after every change. It has
  two views in depth and the front, side, top and back flat over rulers. `model.sheet(focus:
  "shade")` closes in on one part when it is too small to judge, and `copy: 1` on one copy of a
  mirrored or repeated part.
- One `Sculpt` holds one model. Build a second model, or a variant to compare, in a second one.

## Traps: where a guess fails

- **Sizes are from side to side, and origins are middles.** `box(size)`, `ellipsoid(size)`, a
  cylinder's and cone's `height` and a torus's `thickness` are full extents; only `radius` is a
  radius. A sphere, box, cylinder, cone and torus are made with their middle at the origin: a
  cone of height 1 spans y -0.5 to 0.5. `s.capsule(from, to, r)`, `s.tube(points, r)` and
  `s.ribbon(points, ...)` are the exceptions: their origin is their first point.
- **`on` stands a solid on an anchor in the anchor's own frame**: its y axis out of the surface,
  its x axis across it (to the right for someone facing it) and its z axis down it, as `recess`
  cuts. So `s.box(Vec3(w, d, h)).on(wall_anchor)` is a panel `w` wide and `h` high, and fits
  `wall.recess(wall_anchor, w, h, d)` exactly. On a top, a solid keeps the axes it was made with.
  A turn made before `on` is kept, in the anchor's frame: `cap.turn(x, -20).on(head.top())` sits
  tipped back, and a four-sided cone turned 45 degrees about y stays square to its post.
  `.on(anchor, sink: 0.05)` sets it into the surface, `lift:` raises it, `roll: 30.0` turns it
  about the surface's direction and `lean: 12.0` tips its top toward `toward` (+z, forward, unless
  given) about the point it stands on (a hat). A limb that should grow out of a body starts inside it: `s.capsule(hip.sink(0.05), foot,
  0.1)`. To put a solid's middle on a point without turning it, use `.at(anchor.position)`.
- **`sink` and `lift` give a point, `sunk` and `lifted` an anchor.** `anchor.sink(0.05)` is a
  `Vec3` for a capsule's end; `anchor.sunk(0.05)` is the anchor moved in, to stand something on.
- **`+` keeps both solids' triangles as they are.** Overlapping solids draw as one, and a check
  counts them as one piece, but a see-through look would show the hidden faces. `-`, `&`,
  `recess`, `drill`, `cut_below` and `stroke` cut real holes; they cost more than `+`, so join with
  `+` and cut only where a hole must show.
- **A body that swells and narrows (a fish, a torso, a hull) is a `loft`**: `s.loft(spine,
  sizes)` sweeps an ellipse `sizes[i].x` wide and `sizes[i].y` high along a smooth curve through
  the spine points; an end of size `Vec2(0.0, 0.0)` closes to a point. `shape:` sweeps any closed
  outline drawn in the unit square instead (a U hull, a lens blade, a star), corners kept sharp;
  `shape_end:` and `morph:` turn it into another (a bottle square below, round at the neck).
  `smooth: true` runs outlines, and a `lathe`'s, on curves through their points.
- **Color part of a surface with `paint`, not a cut**: `fish.paint(s.box(...).move(...)
  .part("belly", white))` paints the fish's surface inside the box as "belly", split exactly, its
  shape unchanged and the box not drawn: bellies, wing tips, bands, painted doors. A region may
  be many solids joined with `+`, overlapping or touching, such as a sign's pixel letters.
- **Words are `s.text("ELIXIRS", height, thickness)`**: each letter a slab of its outline in a
  built-in bold sans serif (or a .ttf named by `font:`), counters cut through, a capital `height`
  tall, laid along +x from the baseline at the origin. Raise them with `+`, or paint them onto a
  sign with `board.paint(s.text(..., 0.2).move(...).part("gilding", gold))`, the text thicker than
  the board so both faces take it.
- **Two solids melt into one with `blend:`**: `body.union(head, blend: 0.1)` joins them for real
  and rounds where they meet over about 0.1, leaving the rest as it was; `a.subtract(b, blend:
  0.02)` rounds a hole's rim. It costs a real cut, so blend where a soft join shows (a head on a
  body, a limb into a torso) and join the rest with `+`.
- **`smooth(size)` rounds every edge by `size`**, as a ball rolled along it: a box smoothed by
  0.05 keeps its flat faces with round edges, a cut's rims round off too, and by half its width a
  box is a pebble. It costs a remesh, so smooth the solid that needs it, not the model; and
  `.simplify()` thins any solid of very many triangles (a roughened rock) to the tolerance.
- **Curves are made of flat facets**, as many as keep each within `s.tolerance` (a millimeter,
  0.001) of the true curve: a big ball gets more than a thin post, and no part is ever too thin
  to show. A model far from a person's size (a 1 mm gem, a 500 m castle) sets `s.tolerance` to a
  thousandth of its size before building. `.lowpoly(8)` cuts every circle in a solid into exactly
  8 pieces, for a low-poly look or a cheap far copy.
- **A spot, a badge or a panel on a curved surface is a `patch`**, not a flat solid pressed
  against it: `skin.patch(anchor, width, height)` is the skin itself there, raised a little. Take
  it of the skin alone (the body, before the rest is joined), name it, and join it.
- **Left is `+x`.** The model faces `+z`, so its own left is on the right of the front view.
  Build one side and `.mirror()` it.
- **A check finds what floats; `gap` finds what was meant.** `model.gap("hat", "head")` is how far
  apart two parts are, 0 where they touch, minus how deep they overlap. `sheet(hide: ["hat"])`
  shows what a part covers, and `check(hide: ["leaves"])` checks the rest without it.
- **`top()`, `front()` and the other sides are the furthest points that way.** For a point
  elsewhere use `anchor.shift(right, up)` (slid along the surface: the way to spread things over
  a long body), `top_at(x, z)` and `bottom_at(x, z)` (above a ground point), `cast(from, toward)`
  (where a ray meets the solid), `surface(direction)` (from the solid's middle, which on a long
  solid crowds toward its middle), on a limb `side(share, toward)`, and `tip()`, the end of a limb
  or of any solid along its own y axis (a cone's narrow end, however it was turned).
- **Solids given the same name are one part.** Name each thing once, or give copies the same
  name on purpose.
- **A name given before holds.** `.part()` names only what has no name yet, so a cut or shared
  piece of a named solid keeps that name on its pieces: `(body & band).part("hoops")` stays
  "staves" outside, where the body was named. Write `(body & band).bare().part("hoops")`. The
  check says so ("'hoops' keeps the name 'staves' given before").
- **Call `.grounded()` on the finished model**, not on its pieces, when it must stand on y = 0.
- **A `Solid` is a value.** Every call returns a new solid; `body.move(up)` alone changes
  nothing. A `var all: Solid` is nothing, and `all = all + piece` in a loop builds on it.
- **Directions are the workspace's**, whatever the solid was turned by: `turn(Vec3.up(), 30.0)`
  turns about the solid's own origin around the world's y axis, in degrees. `move` carries the
  origin along, so a moved solid still turns in place; `turn_about(point, axis, degrees)` turns
  it around a point of the world (posts round a well, a door about a far hinge).
- **A problem in a helper function is reported at the helper's line.** Parts give it a name.

## The calls

```snail
use sculpt

fn main()
    var s: Sculpt
    # Basic solids.
    let ball = s.sphere(0.5)
    let crate = s.box(Vec3(1.0, 0.5, 0.8), 0.05)                # size, then how round its edges are
    let egg = s.ellipsoid(Vec3(0.6, 0.9, 0.6))
    let can = s.cylinder(0.3, 1.0, 0.02)                        # radius, height, round
    let horn = s.cone(0.2, 0.6)                                 # radius, height; a third value is the top's radius
    let ring = s.torus(0.5, 0.1)                                # around y: radius, thickness of the tube
    let limb = s.capsule(Vec3(0.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), 0.1, 0.06)
    let tail = s.tube([Vec3(0.0, 0.0, 0.0), Vec3(0.0, 0.3, -0.4), Vec3(0.0, 0.8, -0.5)], 0.08, 0.02)
    let blade = s.ribbon([Vec3(0.0, 0.0, 0.0), Vec3(0.0, 0.3, 0.05), Vec3(0.0, 0.5, 0.2)], 0.04, 0.005, 0.0)

    # Outlines: turned round y, or pushed out along z; and a body swept through ellipses (width, height).
    let vase = s.lathe([Vec2(0.0, 0.0), Vec2(0.2, 0.0), Vec2(0.25, 0.15), Vec2(0.12, 0.35), Vec2(0.15, 0.45), Vec2(0.0, 0.45)])
    let gable = s.slab([Vec2(-0.4, 0.0), Vec2(0.4, 0.0), Vec2(0.0, 0.3)], 0.9, 0.01)
    let fish = s.loft([Vec3(0.0, 0.0, 0.4), Vec3(0.0, 0.0, 0.0), Vec3(0.0, 0.0, -0.4)], [Vec2(0.0, 0.0), Vec2(0.2, 0.3), Vec2(0.02, 0.04)])

    # Joining and cutting.
    let joined = ball + crate.move(Vec3(0.0, -0.4, 0.0)) + horn.move(Vec3(0.0, 0.8, 0.0))
    let melted = ball.union(horn.move(Vec3(0.0, 0.6, 0.0)), blend: 0.08)   # rounded where they meet
    let cut = joined - can.turn(Vec3(1.0, 0.0, 0.0), 90.0)
    let shared = ball & crate
    let hollow = egg.shell(0.03).cut_below(0.0)
    let puffed = crate.grow(0.03)                               # the surface moved out by 0.03
    let lid = crate.pivot(crate.back().position).turn(Vec3(1.0, 0.0, 0.0), -30.0)   # turned about its back edge

    # Surfaces: smoothed, roughened, faceted, made coarse on purpose.
    let pebble = s.box(Vec3(0.3, 0.2, 0.25)).smooth(0.05)       # edges rounded by 0.05
    let boulder = s.sphere(0.4).lowpoly(10).roughen(0.06, 0.25, seed: 3).faceted()

    # Anchors: a point of the surface and the way it faces.
    let chest = crate.front().shift(0.2, 0.1)                   # slid 0.2 right and 0.1 up on the front face
    let badge = s.cylinder(0.05, 0.02).on(chest)                # stands on the face by its base
    let window = crate.recess(crate.front(), 0.2, 0.15, 0.04)   # a box-shaped hollow, 0.2 wide, 0.15 high
    let pane = s.box(Vec3(0.2, 0.01, 0.15)).on(crate.front().sunk(0.04))   # fits the hollow: x across, z down
    let dial = crate.drill(crate.top(), 0.1, 0.05)              # a round hole 0.05 deep
    let knob = s.sphere(0.04).on(crate.top().sunk(0.05))        # on the floor of that hole
    let elbow = limb.side(0.5, Vec3(1.0, 0.0, 0.0))             # half way up the limb, on its +x side
    let hand = s.sphere(0.08).at(limb.end())                    # middle on the limb's far end
    let leaf = s.sphere(0.1).on(tail.tip(), sink: 0.05)
    let spot = egg.patch(egg.front().shift(0.1, 0.2), 0.15, 0.1).part("spots", rgb(120, 70, 30))
    let hat = s.cylinder(0.1, 0.15).on(ball.top(), lean: 15.0)  # tipped forward about where it sits
    let spike = horn.aim(Vec3(0.0, 0.0, 1.0))                   # turned so its y axis points to +z

    # Copies.
    let pair = hand.mirror()                                    # with its image across x = 0
    let legs = can.scale(0.2).move(Vec3(0.3, 0.0, 0.3)).mirror().mirror(Vec3(0.0, 0.0, 1.0))
    let spokes = limb.ring(6, Vec3(0.0, 0.0, 1.0))              # six, turned around z
    let slots = s.box(Vec3(0.02, 0.1, 0.05)).row(5, Vec3(0.05, 0.0, 0.0))
    var bumps: Solid
    for i in 0..4: bumps = bumps + s.sphere(0.1).move(Vec3(i as f32 * 0.3, 0.0, 0.0))

    # Measures.
    let size = crate.size()
    print("{size.x:.2} wide, middle at y {joined.center().y:.2}, limb ends at y {limb.end().y:.1}")
    let all = s.all([cut, shared, hollow, puffed, lid, vase, gable, fish, pebble, boulder, badge, window, pane, dial, knob,
        hand, leaf, spot, hat, spike, pair, legs, spokes, slots, bumps, ring, blade, melted])
    var mesh = all.mesh()
    print("{mesh.triangle_count() > 0} {elbow.normal.x:.1} {ring.size().y:.1}")
```

```text
1.00 wide, middle at y 0.23, limb ends at y 1.0
true 1.0 0.1
```

## A model in a window, live

`game/workshop` (Windows only for now) draws the model in a window as a game draws it, and builds
it again whenever the program's code changes, so under `snailc run --hot` each save of the
model's code shows at once. See `snailc guide hot` for running a hot session.

```snail
use game/workshop

fn pawn(s: *Sculpt) -> Solid
    let base = s.cylinder(0.3, 0.1, 0.03).grounded().part("base", rgb(230, 225, 210))
    let body = s.cone(0.22, 0.5, 0.08).on(base.top(), sink: 0.02).part("body", rgb(230, 225, 210))
    let head = s.sphere(0.14).on(body.top(), sink: 0.04).part("head", rgb(230, 225, 210))
    return base + body + head

fn main()
    var shop = workshop("pawn")
    while shop.frame()
        shop.show(pawn)
```

- Keep the three lines of `main` as they are: the frame loop must be in `main` for hot changes.
  `show` takes the function that builds the model; it calls it only when the code changes.
- A part's look goes with its name: `.part("shell", rgb(40, 120, 60), look: spots(rgb(20, 30,
  20), 0.08).shine(0.15))`; `metal()`, `glow(1.5)`, `stripes(color, width, line)` (`line` 0.1
  for thin lines), `bricks(mortar, width, height)`, `speckles(color, size)`, `staves(color,
  count)` (a barrel's), `rings`, `waves`, `grain`, `cells(color, size)` (rounded hollows, as of
  leaves or hammered metal) and the rest are in
  `docs/sculpt.md`. Sheets show the patterns, so you can review them without a window. A pattern
  goes with what is done to the solid after `.part(...)`: stripes run across the part's y, so
  turn the look (`stripes(c, 0.06).turned(Vec3(0.0, 0.0, 1.0), 90.0)` runs up and down, as
  planks) or name a plank standing on its edge, then turn it flat. `.bumped(depth)` stands the
  pattern out in the light without moving a triangle (`cells(light_green, 0.12).bumped(0.03)` on
  a blob is a stylised tree's leaves); sheets show its color only, so look in the window.
  `snailc hot send "style clay"` (or `parts`, `lit`) changes how the window draws the whole
  model, and `"level 2"` shows a coarser level of detail, as a game draws it far away.
- Many copies (a meadow, a forest, a wall) are one `s.scatter([tuft, stone], Vec3(0.3, 1.0,
  0.3), [40, 1, 40], jitter: 0.1)`, not a loop of unions: a game draws each copy as an instance of
  one of a few meshes.
- A model moves by joints: `limb.joint("elbow", elbow_point)` makes a rigid piece, and
  `shop.play(model, move)` with `fn move(pose: *Pose, t: f32)` calling `pose.turn("elbow",
  axis, degrees)` animates it; `joint("elbow", point, bend: 0.1)` bends the skin round the joint
  in a game instead of folding it. `snailc hot send "time 0.5"` shows a moment, paused. Join
  joints with `+`, not by cutting. `docs/sculpt.md` has the rest.
- `snailc hot send "report"` answers with the model's measures and problems, `"sheet pawn.png"`
  saves its review sheet and `"sheet head.png head"` a close-up of a part, `"view front"` (or
  `back`, `left`, `right`, `top`, `corner`) turns the view for `snailc hot shot`.
- Someone watching can click the model and type a note. `snailc hot send "notes"` gives them to
  you with the part and the line of your program each is about: `'head', made at main.snail:6:20,
  at (0.02, 0.61, 0.11): a bit bigger`. Act on them, then `snailc hot send "notes clear"`.

## In a game

`use game/sculpted` draws a model in a lib/game window's 3D scene: `scene.sculpted(shape)` sends
it at four levels of detail and `scene.draw_sculpted(&model, place)` draws the coarsest that looks
the same on screen. `shape.collider()` answers collisions from the same triangles. A part whose
color has alpha below 1 (`rgba(200, 230, 255, 90)`) draws see-through, glass over the liquid in a
bottle, and `draw_sculpted(&model, place, rgba(...))` with alpha below 1 fades the whole model.
`scene.live_sculpted(model_fn, name: "rock")` makes a model again whenever its code changes under
`--hot`; a lambda that passes literals is fine there, as `scene.live_sculpted(|s| flag(s, 2),
name: "flag 2")`, since it captures nothing. A flat panel cut with many windows is left in fans of
thin triangles: `.simplify()` makes it of a quarter as many, looking the same. `snailc guide game` and `docs/sculpt.md` ("In a game") have the rest.
