# The sculpt library

`lib/sculpt` makes 3D models from code. A model is a solid: basic solids and outlines joined, cut,
smoothed and placed on each other. Every solid is made into triangles, as finely as its size needs,
and everything else comes from those triangles: the model's measures, a sheet to review, checks
that find a floating or buried part before anyone looks, the meshes a game draws at levels of
detail, colliders, and the bodies a pose moves. A model of a few hundred solids is made in
milliseconds, so it is made again whenever its code changes.

It is built for models written by an AI, or by a person who thinks the same way: in parts and how
they relate ("the ears stand on the head"), not in coordinates worked out by hand, and never in
triangles. What comes back is text that can be acted on, such as `'ears' floats: it is 0.035
from 'head'`, and pictures with rulers.

It comes with `snailc`, mounted by name:

```toml
libs = ["sculpt"]
```

The library is plain Snail over `lib/math` and `lib/base`, and runs on Windows and Linux. The
window that shows a model while its code changes is `game/workshop`, and `game/sculpted` draws
models in a game, both in `lib/game`. The library is new and not yet stable; its interfaces will
change. `snailc api sculpt` lists every call with its comment.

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
    return body + head + nose + arm

fn main()
    var s: Sculpt
    let model = snowman(&s)
    var report = model.check()
    report.print_all("snowman")
    var picture = model.sheet()
    picture.save("snowman.png")
```

```text
snowman: 4 parts, 5 solids, 4664 triangles, in one piece
  size 1.730 x 1.500 x 1.080, from (-0.865, 0.000, -0.500) to (0.865, 1.500, 0.580)
  volume 0.632, lowest point y = 0.000 (of 'body')
  'body': 1.00 x 1.00 x 1.00, x -0.50 to 0.50, y 0.00 to 1.00, z -0.50 to 0.50
  'head': 0.60 x 0.60 x 0.60, x -0.30 to 0.30, y 0.90 to 1.50, z -0.30 to 0.30
  'nose': 0.10 x 0.10 x 0.30, x -0.05 to 0.05, y 1.15 to 1.25, z 0.28 to 0.58
  'arms': 1.73 x 0.43 x 0.06, x -0.87 to 0.87, y 0.64 to 1.06, z -0.03 to 0.03
  no problems found (surfaces closer than 0.0020 count as touching)
```

## Conventions

- `+y` is up and a model faces `+z`. Its own left is `+x`, as glTF has it, so `+x` is on the
  right of a picture taken from the front, and `left()` is the `+x` side.
- Lengths are whatever the model says they are; the default tolerance (below) suits meters. Sizes
  are from side to side (a box's `size`, a cylinder's `height`, a torus's `thickness`), except
  where a call says radius. Angles are degrees.
- A direction is any `Vec3` (`Vec3(0.0, 1.0, 0.5)`, `Vec3.up()`, `-direction`); it need not be a
  unit vector. Directions and axes are the workspace's own, never a solid's.
- Colors are lib/math's `Color`: `rgb(240, 130, 40)`, or `Color(1.0, 0.5, 0.2, 1.0)`.
- One `Sculpt` holds one model: its parts are the workspace's. Build a second model in a second
  `Sculpt`, or after `s.clear()`.

## Solids

A `Sculpt` is the workspace solids are made in, and a `Solid` is a handle to one of them. A solid
never changes: every operation returns a new one, so a solid can be used in several places. A
solid is a recipe until its triangles are asked for, which is cheap.

Every solid has a frame, its own origin and y axis, which it turns and scales about and stands
along:

| Call | The solid | Its origin |
|---|---|---|
| `s.sphere(radius: f32)` | A ball | Its middle |
| `s.box(size: Vec3, round: f32 = 0.0)` | A box `size` from side to side, its edges rounded by `round` | Its middle |
| `s.ellipsoid(size: Vec3)` | An egg or a lens `size` from side to side | Its middle |
| `s.cylinder(radius, height, round = 0.0)` | A cylinder along y, `height` from end to end, its rims rounded by `round` | Its middle |
| `s.cone(radius, height, top_radius = 0.0)` | A cone along y, `radius` at the bottom | Its middle, half way up |
| `s.torus(radius, thickness)` | A ring around the y axis: a tube `thickness` across on a circle of `radius` | Its middle |
| `s.capsule(from: Vec3, to: Vec3, radius, end_radius = radius)` | A round limb between two points: two balls and the cone that touches both | `from`; its y axis points to `to` |
| `s.tube(points: []Vec3, radius, end_radius = radius)` | One tube through the points, straight between them, each bend rounded over half its thickness, tapering from one radius to the other, with round ends | The first point, its y axis along the first run, so `on` stands that run up from a surface, as a horn grows; make a tube that lies along a surface, such as a coiled rope, with its points where they go, or place it with `at` |
| `s.ribbon(points: []Vec3, width, end_width = width, thickness = a tenth of the width, across)` | A flat strip through the points, each bend rounded over half its width, tapering from one width to the other: a blade of grass, a leaf, a strap. Its width lies along `across`, level and square to its run when left out. A `thickness` of 0 is one sheet, seen from both sides | The first point |
| `s.slab(outline: []Vec2, thickness, round = 0.0)` | A 2D outline of the xy plane, x right and y up, made `thickness` thick along z: a leaf, a gear, a sign, a letter, a roof's gable. The outline closes from its last point to its first, may run either way round, and must not cross itself; `round` rounds the edges of its faces | Where its points are measured from |
| `s.text(words, height, thickness, font = "", spacing = 0.0)` | The words as solids (to center them, move by `-text.center()`: the first letter's side bearing puts the box a little right of the origin), each letter a slab of its outline in the font with its counters (the holes of an O, an A, an 8) cut through, a capital letter `height` tall and `thickness` thick along z, centered on z = 0: a shop's sign, a label, numbers on a door, runes. Letters are kerned as the font says (an A tucks in beside a V). A `"\n"` starts a line below; `spacing` adds room between letters. `font` names a .ttf file; the one built in is Zen Kaku Gothic New Bold, a sans serif with the Latin letters (lib/sculpt/fonts, SIL Open Font License). Raised letters are `board + s.text(...).move(...)`; painted ones are `board.paint(s.text(...).part("gilding", gold))` with the text thicker than the board, so both faces take it | At the left end of the first line's baseline |
| `s.lathe(outline: []Vec2, smooth = false)` | The solid an outline sweeps turning around the y axis: a vase, a bottle, a bowl, a lamp, a chess piece. Each point is (distance from the axis, height); an outline that starts and ends on the axis is solid, one that does not is a ring. Corners sharper than 40 degrees stay sharp, gentler ones are smooth. With `smooth`, the outline runs on a smooth curve through its points, so a few points make a belly; a point given twice keeps a corner | On the axis, where its points are measured from |
| `s.loft(spine: []Vec3, sizes: []Vec2, up = +y)` | A body swept along a smooth curve through the spine, its cross-section at each point an ellipse `sizes[i].x` wide and `sizes[i].y` high, square to the curve, swelling and narrowing smoothly between the points: a fish, a boat's hull, a torso, a bottle on its side, a worm, a tail. The sections' height turns as near to `up` as the curve lets it; an end of size `Vec2(0.0, 0.0)` closes to a point, any other is closed flat | The first point |
| `s.loft(spine, sizes, up, shape: []Vec2, shape_end: []Vec2 = [], morph: []f32 = [], smooth = false)` | The same sweep with any closed outline as its cross-section: `shape` is drawn in the square from -0.5 to 0.5 (x across and y up, as a slab's outline lies in the xy plane for a spine along +z) and scaled by `sizes` as the ellipse is. A U for a hull, a lens for a blade, a star, an L; its corners keep sharp edges along the body, and concave outlines close flat at the ends. `shape_end` turns it into another outline along the spine, by `morph` (0 for `shape`, 1 for `shape_end`, one per spine point; evenly along it when left out): a bottle square at its body and round at its neck. With `smooth`, the outlines run on smooth curves through their points | The first point |
| `s.nothing()` | No solid: what a union in a loop starts from, as a `var all: Solid` does | |
| `s.all(solids: []Solid)` | The solids as one | The first solid's |

All but `capsule`, `tube`, `ribbon` and `loft` are made around the workspace's origin and then
moved.

| Call | Gives |
|---|---|
| `a.union(b)`, `a + b` | Both as one. Their triangles are kept as they are, overlapping where the solids overlap: it draws as one solid and costs nothing |
| `a.union(b, blend: 0.05)` | Both joined for real and melted into each other where they meet, rounded over about `blend`, as clay pressed together: a head onto a body, a limb into a torso, a handle into a mug, a trunk into the ground. Away from where they meet both stay exactly as they were, sharp edges and all; each keeps its part, the seam between them in the middle of the round |
| `a.subtract(b)`, `a - b` | `a` with `b` cut out: a hole, a window, a bite. The walls of the cut are of `b`'s part and color when it has one, and of `a`'s where they cut it otherwise. With `blend:`, the rim of the cut is rounded over that distance, as a hole worn smooth |
| `a.intersect(b)`, `a & b` | What both share; with `blend:`, the edges where their surfaces meet rounded |
| `a.move(by: Vec3)` | Moved; its origin moves with it |
| `a.at(point: Vec3)` | Moved so its origin is at `point`, not turned |
| `a.turn(axis: Vec3, degrees)` | Turned about its own origin around a workspace direction, right-handed: counterclockwise seen from the tip of `axis`. `move` carries the origin along, so a moved solid still turns in place |
| `a.paint(region)` | Its shape as it was, the part of its surface inside `region` painted as `region`'s part: a fish's pale belly, a gull's black wing tips, a band round a pot. The surface is split exactly where `region` crosses it; `region` is not drawn. A region may be many solids joined with `+`, overlapping or touching (a sign's pixel letters): each paints in turn. Name the part on the region: `fish.paint(s.box(...).move(...).part("belly", white))` |
| `a.turn_about(point: Vec3, axis: Vec3, degrees)` | Turned around `axis` through `point`, a point of the workspace: posts set round a well, a door about a hinge `move` carried elsewhere. Its origin turns with it |
| `a.aim(direction: Vec3)` | Turned about its origin, the shortest way, so its y axis points along `direction` |
| `a.scale(factor)`, `a.stretch(factors: Vec3)` | Scaled about its own origin: a ball stretched into an egg, a box into a plank |
| `a.pivot(point: Vec3)` | The same solid with its origin set to `point`: what it turns about from then on, as a door about its hinge |
| `s.scatter(solids, spacing, counts: [3]int, jitter = 0.3, turn = true, smallest = 1.0, largest = 1.0, seed = 1)` | Copies over a grid of cells `spacing` apart, `counts` along x, y and z around the origin: in each cell one of `solids` picked at random, the point at its origin moved from the cell's middle by up to `jitter` of the cell, turned at random around y when `turn`, scaled between `smallest` and `largest`. A meadow of tufts, a forest, a scree of stones. A game draws each copy as an instance of one of a few meshes |
| `s.repeat(solid, spacing, counts)` | The same solid over a grid of cells, unmoved: posts, bricks, windows. A `scatter` without the chance |
| `a.mirror(normal = +x, through = origin)` | The solid with its mirror image across a plane of the workspace: x = 0 unless given. The pair's origin is on the plane beside the solid's, so it scales and turns about the plane |
| `a.flipped(normal, through)` | The mirror image alone |
| `a.ring(count, axis = +y, through = origin)` | `count` copies turned evenly around a line of the workspace. The ring's origin is on that line, level with the solid's, so `petal.ring(6).scale(0.8)` draws the petals in toward the stem |
| `a.row(count, step: Vec3)` | `count` copies, each `step` from the last |
| `a.grow(by)` | The surface moved out by `by` (in when below 0); where faces meet at an edge, each face moves by `by`, so a box grown stays a box |
| `a.shell(thickness)` | The solid hollowed to a wall `thickness` thick inside its surface, which stays where it was; cut it open to see in |
| `a.cut_below(height = 0.0)` | Everything below `height` cut away: a flat base |
| `a.smooth(size = 0.0)` | Every edge and corner rounded as a ball of radius `size` rolled along it would round it: inside the solid round an outer edge, outside it in an inner corner. Faces the ball reaches everywhere stay as they were, flat or curved, so a box smoothed by 0.05 is a box with round edges, by half its width a pebble, and a cut's rims round off as cleanly as a box's edges. Where the solid is thinner than about twice `size` the round is smaller, so a thin wall is rounded, not lost; nothing is rounded over more than half the thinnest side of each closed surface in it, and 0 rounds over a tenth of it. Its triangles are made as small as the rounds need, then thinned wherever that stays within half the tolerance: a 1 m box smoothed by 0.05 has 2,652, flat faces and straight rounds in long strips |
| `a.simplify(within = 0.0)` | Made of as few triangles as keep it within `within` of the surface it was, the workspace's tolerance when 0: a flat face takes two triangles however finely it was made, curves keep what they need, sharp edges and the seams between parts stay. For a solid of very many triangles (a roughened rock, a dense scatter, a flat panel cut with many windows, which a cut leaves in fans of thin triangles: a lattice's sails go from 5,280 triangles to 1,296) a game draws many of |
| `a.roughen(height, size, seed = 1)` | The surface pushed in and out by noise up to `height`, in lumps about `size` across: a boulder from a ball, a rough wall, bark. Its triangles are first made even, their edges a third of the lumps' size (a 27 cm stone with 6 cm lumps takes some 1,800), sharp edges kept |
| `a.faceted()` | Every face lit flat, so its facets show: a cut gem, a low-poly rock |
| `a.lowpoly(pieces = 8)` | Every circle in the solid cut into `pieces` straight pieces, whatever its size: 6 to 12 give the low-poly look of a game whose rocks, trees and barrels show their facets (with `faceted`), and a cheap far copy |
| `a.part(name: str, color: Color, look: Look = Look())` | The solid as a named, colored part. Solids given the same name are one part. Where a named solid is named again, its own name holds |
| `a.bare()` | The solid without its parts: the part it is given next names all of it |

A combined solid keeps the frame of its first solid, except a ring and a mirrored pair, whose
origin is on their axis or plane.

### How fine

A curve is cut into straight pieces, as many as keep every piece within `s.tolerance` of the true
curve: a millimeter, `0.001`, unless the program sets it before building the model. A circle of
radius `r` gets `pi * sqrt(r / (2 * tolerance))` pieces, at least 6 and a multiple of 4, so a
ball 1 meter across has 52 around and a post 2 centimeters across has 8. Nothing is ever too thin
to show. A surface that curves two ways, as a ball does, strays up to twice the tolerance at the
middle of a facet. A model far from a person's size sets `s.tolerance` to about a thousandth of its size: a
1 mm gem `0.000001`, a 500 m castle `0.5`. `lowpoly(pieces)` sets the pieces round every circle of
a solid outright. Flat faces cost two triangles whatever their size.

## Placing by anchors

An `Anchor` is a point of a solid's surface (`position`) with the unit direction the surface faces
there (`normal`). Models are placed by anchors, so a change to one solid carries what stands on it.

| Call | The anchor |
|---|---|
| `a.top()`, `bottom()`, `left()`, `right()`, `front()`, `back()` | The solid's furthest point up, down, to `+x`, `-x`, `+z` and `-z`. Where a whole face is furthest, as on a box, its point in line with the solid's middle, and over the hole at the face's level where the face has a hole there (a jar's mouth, a recessed bed), so what stands on it is centered. On a tapered solid the furthest point is an edge: use `cast` for a point on a sloping face |
| `a.surface(direction: Vec3)` | Where the line from the middle of the solid's box along `direction` leaves the solid |
| `a.top_at(x, z)`, `a.bottom_at(x, z)` | On top of the solid, or on its underside, straight above the ground point: where a leg meets a body |
| `a.cast(from: Vec3, toward: Vec3)` | Where a ray first meets the solid |
| `a.side(share, toward: Vec3)` | On the side of a capsule, tube or ribbon, `share` of the way along it, following its bends, facing `toward`: a branch's root on a trunk, a leaf on a bent stem |
| `a.tip()` | At the very end of a capsule or tube, facing the way it runs; on any other solid where its own y axis leaves it, facing along that axis however it was turned: the narrow end of a cone lying on its side, a pointed cone's point, a cylinder's end |
| `anchor.shift(right, up)` | The anchor slid along the surface, for someone facing it from outside: `torso.front().shift(0.4, 0.45)` is a chest's upper corner. On a surface that faces mostly up, right is `+x` and up is `-z`, as in a picture taken from above. A sunk or lifted anchor stays as deep or as high where it lands: `front().sunk(0.1).shift(0.2, 0.0)` is on a recess's floor |
| `anchor.sunk(by)`, `anchor.lifted(by)` | The anchor moved under or off the surface: the floor of a hole that deep |
| `anchor.across()`, `anchor.upward()` | The directions to the right and up along the surface there, for someone facing it |

| Call | Gives |
|---|---|
| `b.on(anchor, lift = 0.0, sink = 0.0, roll = 0.0, lean = 0.0, toward = +z)` | `b` standing on the anchor, turned into the anchor's frame: its y axis out of the surface, its x axis `across` it and its z axis down it, the frame `recess` cuts in, so `s.box(Vec3(w, d, h)).on(a)` on a wall is a panel `w` wide and `h` high that fits `wall.recess(a, w, h, d)`. On a top, a solid keeps the axes it was made with. The axes are those it was made with, so a turn made before `on` is kept, in the anchor's frame: `cap.turn(x, -20).on(head.top())` is a cap tipped back, and standing, it counts as made as it stands. Its base (its lowest point along the anchor's direction) rests on the anchor's point. `sink` lowers it into the surface: a capsule sunk by its radius grows out of it, a ball sunk by its radius is a dome. `roll` turns it about the anchor's direction, and `lean` tips its top about the anchor's point toward `toward`, as a hat is tipped (toward +z, forward, over the eyes; toward -z, back), both in degrees |
| `a.patch(anchor, width, height, roll = 0.0, round)` | A patch of `a`'s own skin at the anchor, raised a little, following the surface however it curves: a spot, a badge, a panel. It has no part: name it and join it to the model. Take patches of the skin, not of a finished model |
| `b.at(anchor.position)` | `b` with its origin on the point, not turned |
| `anchor.lift(by)`, `anchor.sink(by)` | The point `by` outside or inside the surface, along the way it faces: `s.capsule(hip.sink(0.05), foot, 0.1)` starts a leg inside the body. A point straight under an anchor is `anchor.position - Vec3(0.0, by, 0.0)` |
| `a.drill(anchor, radius, depth)` | `a` with a round hole cut straight in at the anchor |
| `a.stroke(from: Anchor, to: Anchor, width, pieces = 8)` | A round line `width` across lying on `a`'s surface between two of its anchors, walked over the outside of it in `pieces` runs of even length: subtract it for a mouth or a groove, join it for a seam, a keel or a ridge |
| `a.recess(anchor, width, height, depth, round = 0.0)` | `a` with a box-shaped hollow cut straight in: `width` across and `height` up along the surface, `depth` deep. Its floor is `anchor.sunk(depth)` |
| `a.end()`, `a.along(share)`, `a.axis()` | A capsule's, tube's or ribbon's far end, the point `share` of the way along it by its length, following its bends, and the way its y axis points, each a `Vec3` |
| `a.grounded(height = 0.0)` | Moved straight up or down so its lowest point is at `height` |
| `a.bounds()`, `a.size()`, `a.center()` | The smallest box around the solid (an `Aabb` with `min` and `max`), its size and its middle |

An anchor is found on the same triangles the model is drawn with, so what stands on a curved
surface stands on the facet under it.

## Checks

`solid.check(pose = null, hide = [])` returns a `ModelReport`: the model's `parts`, `solids` (its
separate surfaces: a ball, a box with a window cut in it, each copy `mirror`, `ring` and `row`
make), `pieces`, `triangles`, `box`, `volume`, the part its `lowest` point belongs to, a
`PartMeasure` for each part, and its `findings`. `report.print_all(name)` prints them, each
problem on a line that starts with the file and line of the program that made the solid, as a
compiler's error does:

```snail
use sculpt

fn robot(s: *Sculpt) -> Solid
    let head = s.box(Vec3(1.0, 1.0, 1.0), 0.05).part("head", rgb(180, 185, 195))
    let sockets = s.cylinder(0.12, 0.2).turn(Vec3(1.0, 0.0, 0.0), 90.0).move(Vec3(0.2, 0.1, 0.5))
    let face = head - sockets.mirror()
    let eyes = s.sphere(0.08).move(Vec3(0.2, 0.1, 0.45 + 0.07)).mirror().part("eyes", rgb(255, 220, 120))
    let button = s.sphere(0.05).move(Vec3(0.0, -0.2, 0.0)).part("button", rgb(200, 40, 40))
    return face + eyes + button

fn main()
    var s: Sculpt
    var report = robot(&s).check()
    report.print_all("robot")
```

```text
robot: 3 parts, 4 solids, 1712 triangles, in 3 pieces
  size 1.000 x 1.000 x 1.100, from (-0.500, -0.500, -0.500) to (0.500, 0.500, 0.600)
  volume 0.987, lowest point y = -0.500 (of 'head')
  'head': 1.00 x 1.00 x 1.00, x -0.50 to 0.50, y -0.50 to 0.50, z -0.50 to 0.50
  'eyes': 0.56 x 0.16 x 0.16, x -0.28 to 0.28, y 0.02 to 0.18, z 0.44 to 0.60
  'button': 0.10 x 0.10 x 0.10, x -0.05 to 0.05, y -0.25 to -0.15, z -0.05 to 0.05
  problem: main.snail:7:78: 'eyes' floats: it is 0.040 from 'head'; moving it by (0.000, 0.000, -0.040) closes the gap (2 times, from this line)
  problem: main.snail:8:64: 'button' never shows: it is buried in 'head'
```

The two eyes float 0.04 in front of the floors of their sockets, each a piece of its own, and the
two findings from one line are merged into one.

- A finding names a solid by its part. Where the part has other solids too, it also names the
  basic solid and gives that solid's line: "this sphere of 'sacks' never shows: it is buried in
  'crate'", at the line that made the sphere, not the line of the `.part()` the sacks share.
- **A piece that floats** touches nothing of the model's body, the piece that holds the first
  solid the program made. The finding names its part, the part whose surface is nearest to it,
  the distance between them, and the move that closes the gap: the nearest points of the two,
  drawn together until they stop moving.
- **A solid that never shows** is buried inside another, or cut away entirely. The inner wall of
  a `shell` faces inward and is part of the solid around it, not buried.
- **A cut that cuts nothing** does not reach what it cuts.
- **A part that never shows** has none of its triangles left.
- **A name given before that holds**: a part named on a cut, a shared piece or a blend of solids
  named before keeps their names on a tenth or more of it (`(body & band).part("hoops")` with the
  body named "staves"), or a part named on solids all named before takes none of it. `.bare()`
  before `.part()` names it all.
- **A surface left open** has edges that border one triangle only: cracks or holes, where a join
  or cut of solids that touch along a whole line went wrong. The finding gives how many and a
  point near one. Solids joined with `+` that lie flush share edges among more triangles, which is
  no fault; a ribbon of no thickness is one open sheet by its nature, and is left out.

Two surfaces touch where one reaches into the other or comes within `report.cell` of it: twice the
tolerance, or a five-thousandth of the model's size if that is more. Only the twelve nearest
floating pieces are reported one by one; one more finding counts the rest. A problem is at the
line that named the part, or made the solid when it has no part: a solid made in a helper function
is reported at the helper's line. A test can hold a model to its report:
`assert(model.check().ok())`. `model.check(hide: ["leaves"])` leaves parts out and checks the rest
alone: what floats among a tree's branches once its leaves are gone. A part left out has the line
`left out`. The volume is sampled on a grid, right to about two digits.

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
with rulers at one scale, so sizes and positions can be read off. The sheet is drawn on the CPU by
tracing rays through the model's triangles, on every core, with no window and no GPU: about 70 ms
for a lighthouse of 17,000 triangles. Patterns are laid pixel by pixel, as a game's shader lays
them. A part whose color has alpha below 1 is see-through in every view, as in a game: a jar's
glass shows the balls in it, and lets the light through to them.

`solid.sheet(focus: "head")` closes every view in on one part, still drawn with the model around
it, for what is too small to judge on the whole sheet, and `solid.sheet(hide: ["hat"])` leaves
parts out of the picture, to see what they cover. A part placed more than once, as by `mirror`,
`row` or `ring`, has copies numbered from 0 in the order they are made: `solid.part_copies("ear")`
counts them and `solid.sheet(focus: "ear", copy: 1)` closes in on one.

`mesh.picture()` draws a mesh on the CPU with its triangles' edges, and `mesh.draw_into(picture,
left, top, size, eye)` draws it into part of a picture, to see where triangles are spent.

## Triangles

`solid.mesh(tolerance = 0.0, pose = null, hide = [], plain = false, fewest = 6)` returns a
`SolidMesh`: positions, normals and colors at the vertices, three indices a triangle, and for each
triangle its part space (`faces`, into `spaces`: the part and the map into the space it was named
in) and the basic solid that made it (`leaves`). Triangles wind counterclockwise seen from
outside; a sharp edge has a vertex on each side with its own normal. Its colors carry its parts'
patterns at the vertices, or with `plain` only the parts' colors, for a shader that lays the
patterns itself. `mesh.volume()`, `area()`, `bounds()` and `loose_edges()` measure it,
`only_part(index)` and `picked(keep)` take some of its triangles, and `compacted()` joins the
vertices that share a place, a normal and a color, as a GPU draws them cheapest: a cut leaves each
of its polygons with vertices of its own, and the lighthouse below goes from 20,216 vertices to
10,951 in a millisecond. `game/sculpted` sends its meshes compacted.

`solid.made_mesh()` is the solid's mesh kept in the workspace, and `solid.query()` a tree of boxes
around its triangles (sculpt/query's `MeshQuery`: `ray`, `nearest`, `inside`, `distance`,
`normal_near`), which anchors and checks ask; `query_of(&mesh)` makes one for any mesh.

| Model | Triangles | Made in (release) |
|---|---|---|
| The snowman above | 4,664 | 0.9 ms |
| A lighthouse on a rocky islet: 45 surfaces, windows and a door cut in, 13 rocks cut flat below | 17,477 | 45 ms |
| The same lighthouse built from distance fields, before this library made triangles | 12,448 | 37 s |

## In a game

A game draws a model's triangles and asks them about collisions:

```snail
use game
use game/sculpted

fn boulder(s: *Sculpt) -> Solid
    return s.sphere(0.6).lowpoly(10).roughen(0.12, 0.4, seed: 7).faceted()
        .stretch(Vec3(1.2, 0.8, 1.0)).part("rock", rgb(130, 120, 110))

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

- `scene.sculpted(shape, levels = 4)` returns a `SculptedModel`: the model at `levels` levels of
  detail, sent to the GPU. It is made once, at the tolerance, and each coarser level is simplified
  from it until it strays up to 4^k times the tolerance, so a smoothed or blended model pays for
  its making once and a far level takes a few hundred triangles. `scene.draw_sculpted(&model, place, color)`
  draws the coarsest level whose facets stray at most half a pixel where the model comes nearest
  the camera, and returns the level it drew, 0 the finest: a model far away costs a few hundred
  triangles, with no distances tuned by hand. `scene.draw_sculpted_all(&model, places)` draws a
  copy at each of a list of places, each at the level its own size needs: grass tufts or fence
  posts in one call. `model.bodies[0]`'s `triangles` and `within` give each level's triangles and
  tolerance. `scene.solid(shape, tolerance)` is one mesh, as fine as it was made.
- A model's triangles, once made, are kept on disk in the project's `build/sculpt-cache` (the
  nearest folder above the program, or else above the folder it started in, that holds a
  snail.toml), so its debug, hot and release builds share them; a program in no project keeps
  them in `sculpt-cache` beside itself. Each file is named by a hash of everything that shapes them: every measure of every solid (not the lines of code that
  made them), the outlines and paths they use, the tolerance, and the source of lib/sculpt's
  mesh-making files, built into the program. A game started again reads them instead of making
  its models (the 0.1.10 fresh session's eight-model game: 2.2 s cold, 0.27 s warm), and under
  `--hot` only a changed model is made again. Colors are painted from the parts as they are now.
  `SNAIL_SCULPT_CACHE=0` in the environment turns it off, and another value names the folder to
  keep them in; deleting the folder empties it. A model
  with joints is kept body by body; one with scatters is made each time.
- `scene.live_sculpted(model_fn, name: "rock", levels = 4)` returns a `LiveSculpted`: the model,
  its meshes and, once `collider()` asks for it, its collider, made again whenever a change comes
  in under `snailc run --hot`, so a model saved shows in the running game at once, as in the
  workshop. It owns its workspace and frees what it made before. It is made where the game keeps
  it, the first time `scene.draw_live(&live, place)`, `live.collider()` or `live.refresh()` asks;
  keep it in a `var` of its own, since its solids and its collider's places point into it.
  `refresh()` returns true when it made the model again, for a game that laid things out from its
  shape. `live.model` is its `SculptedModel` once made.
- A window that draws live models answers `snailc hot send "report"` with each one's parts, size,
  lowest point and the problems its check finds (or `"report rock"` for one), and `"sheet
  rock.png rock cap"` with a review sheet of the model named rock closed in on its part "cap", as
  the workshop answers them. `live_report(name)` gives the same text to the program.
- A part's look shows: its shine, metal and glow go to a material of the engine's own for each
  look, and its pattern is laid pixel by pixel by that material's shader (shaders/sculpted.hlsl),
  in the space the part was named in, so a checked slab of twelve triangles shows every check. A
  level is one mesh for each look and part space among its parts. Glossy and metal surfaces mirror
  the sky and the ground. The meshes cast into the renderer's first sun shadow map and take its
  shadow when the game turns it on with `scene.sun(box)`, as the game's own meshes drawn with
  `scene.draw` do. `scene.draw_look(mesh, place, color, look)` draws a game's own mesh in any
  look, shining, glowing or patterned as a part of that look draws, see-through when the color's
  alpha is below 1; `scene.material_for(look, color)` is its material, for `renderer.draw_with`.
  A part whose color has alpha below 1 (`rgba`) draws see-through the same way, after everything
  solid and without hiding what is drawn after it, and so does a whole model drawn with a color
  whose alpha is below 1 (`scene.draw_sculpted(&model, place, Color(1.0, 1.0, 1.0, 0.4))`).
  A glow shows a halo when the game turns bloom on (`scene.renderer.bloom_levels = 5`).
- A model with joints is made a body at a time (`solid.bodies()`), each rigid, and
  `scene.draw_sculpted(&model, place, pose: &pose)` places each body by the same `Pose` the
  workshop plays it with. A model whose joints `bend` (`joint(name, pivot, bend: 0.1)`) is instead
  made whole as made and bends smoothly (sculpt/skin): each vertex follows the bodies whose
  surfaces are within the bend of its nearest, weighted by how near they are. Its patterns stay in
  its vertices' colors, which move with them.
- A scatter's solids are made once each, in a copy's own space, and each copy is drawn as an
  instance of one of them at its own level of detail, so a meadow of 1,600 tufts sends a few
  meshes to the GPU.
- `scene.sculpted` is `make_sculpted(shape, levels)`, which makes the meshes on the CPU and can
  run on a thread of its own on a workspace of its own (`Sculpt.copy`), then
  `scene.send_sculpted(&model)`, which sends the meshes and makes the looks' materials.
- A walking character stays on the ground with a ray down and a push out: each frame, move it,
  set its height from `ground.ray(at + Vec3(0.0, 2.0, 0.0), Vec3(0.0, -1.0, 0.0), 4.0)` where the
  ray lands, then `at = props.push_out(at + Vec3(0.0, radius, 0.0), radius) - Vec3(0.0, radius,
  0.0)` keeps a ball around its waist out of walls and props; ramps and steps come for free.
- `solid.collider()` returns a `SolidCollider`: the model's triangles in a tree of boxes. `place(m)`
  puts it in the world (moved, turned, scaled alike along every axis), and then, in world space,
  `distance(p)` (below 0 inside), `normal(p)`, `ray(origin, direction, reach)` (how far to the
  surface, or -1), `touches(center, radius)` and `push_out(center, radius)` (where a ball sunk
  into the solid rests against it, pushed out of each face it is in) answer from the triangles a
  game draws. The questions only read, so a loop's copy or a `let` may ask them.
- A prop placed several times shares one collider: `collider.placed(place)` is a
  `PlacedCollider`, one more place of it with the same questions, and a `ColliderSet` holds the
  places of many colliders (`set.add(&collider, place)`, which gives the place's number;
  `set.move(number, place)` moves it, as turning sails or a swinging door do each frame) and answers `distance(p)` (the nearest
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

The window draws the model as a game draws it (`game/sculpted`): its triangles, lit and shadowed,
with its parts' looks, standing on a floor. `show` takes the function that builds the model and
calls it the first time and again whenever the program's code changes (`hot_changes()`), so under
`snailc run --hot` ([hot.md](hot.md)) a saved change to `snowman` shows at once. A model that
depends on a value the program changes as it runs asks for a new build with `shop.rebuild()`. The
GPU draws only when the model or the view changes, so a window left alone costs next to nothing.

Each new model is checked on a thread of its own, and the window lists what `check` finds, with an
orange marker at each problem. The left mouse button turns the view, the right one pans, the wheel
zooms and the arrow keys turn it too; F frames the model again, and Tab steps through the styles.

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
| `style lit`, `style parts`, `style clay` | Draws the model with its parts' looks, each part in a color of its own, or all of it in one clay to judge its form alone |
| `level 2`, `level auto` | Draws that level of detail, as a game draws it far away, or lets the view's distance choose |
| `hold Left 30` | Turns the view for 30 frames, as holding the arrow key does (lib/game's own message) |

`snailc hot shot` takes a picture of the window, as of any lib/game window. The window's top lines
give the style, the level drawn, its triangles and how long the model took to make.

## Moving models

A model moves by its joints. `solid.joint(name, pivot, bend = 0.0)` makes a solid a rigid piece
that a `Pose` turns about `pivot` and moves, with everything in it: a joint inside a joint moves
with it, as a hand with its arm, and a mirrored copy of a joint is the same joint, posed as a
mirror image.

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
- `model.check(&pose)`, `model.sheet(pose: &pose)` and `model.mesh(pose: &pose)` check, draw and
  make the model posed, so a pose that pulls a piece off is a floating piece. A pose keeps its own
  copy of each joint's name.
- `solid.bodies()` returns a `SolidBodies`: one mesh for the model and one for each joint, each in
  its joint's own space, with each body's place, pivot, joint, parent and bend, and `worlds(pose)`
  gives each body's place posed. A joint is joined to the rest by `+` or `union`; one cut,
  intersected, grown, shelled, smoothed or roughened is an error that names its line.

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
| `staves(color, count)`, `rings(color, width)` | Thin lines up and down, `count` of them round the y axis: a barrel's staves, a melon's ribs; bands round the y axis, `width` apart outward: a log's end, a target. Both are centered on the y axis of the space the part was named in, so name the part before moving the solid |
| `stripes(color, width, line)` | Bands across y whose share of each band and gap together is `line` (0.5 unless given): 0.1 makes thin lines, as between a door's planks |
| `bricks(mortar, width, height, line = height / 8)` | A brick wall: mortar lines `line` wide round bricks of the part's color, `width` long and `height` high, each course set over by half a brick. The courses run along x and z alike, so they wrap round a box's corners; a level face takes one course's color, so give a roof or a top its own part |
| `waves(color, width, height)`, `grain(color, width)` | Bands across y rolling up and down by `height`, each wave four widths long: a mackerel's back, water; wood grain, bands that wander slowly along x |
| `cells(color, size)` | Rounded hollows about `size` across round a scatter of points (cellular noise), `color` rising on the creased ridges between them: a clump of leaves, hammered copper, a toad's back |
| `look.bumped(depth)` | The look's pattern in relief: where its color shows stands `depth` out of the surface (in, below 0), in the part's lengths. The light shows it pixel by pixel and no triangle moves, so it costs nothing and the outline stays smooth: `cells(rgb(150, 178, 72), 0.12).bumped(0.03)` on a green blob is a stylised tree's leaves, `bricks(mortar, 0.2, 0.06).bumped(-0.01)` sinks the mortar |
| `look.turned(axis, degrees)` | The look's pattern turned in the part's space: `stripes(dark, 0.06).turned(Vec3(0.0, 0.0, 1.0), 90.0)` runs up and down, as a door's planks |
| `look.shine(rough)`, `look.glowing(amount)` | The look with that roughness, or that glow |

A part keeps the look it was first named with. A pattern is laid in the space where the part was
named: whatever moves, turns, scales or poses the solid after `.part(...)` carries the pattern with
it, and what was done before does not. Stripes run across y, so for grain along a plank, name the
plank standing on its edge and lay it flat after:
`s.box(Vec3(1.4, 0.24, 0.035)).part("seat", wood, look: stripes(grain, 0.04)).turn(Vec3(1.0, 0.0, 0.0), 90.0)`.
Review sheets show a part's pattern, the same spots in the same places, from the hash the shader
uses, but not its shine, metal, glow or bump; a report's line for a part says its look in words:
`'shell': ...; glossy, spots of rgb(20, 30, 20) 0.080 across`, and `raised 0.030` for a bump.
A bump changes how the light falls, not the shape: a check, a collider and the outline see the
smooth surface, so where the relief must show in the silhouette, `roughen` the solid instead.

The workshop draws the whole model in one of three styles, which Tab steps through and `snailc hot
send "style clay"` sets: `lit`, in light and shadow with each part's look, as a game draws it;
`parts`, each part in a color of its own, to see where one ends; and `clay`, all of it in one
clay, to judge its form alone.

## How it works

- **A tree, made from the top.** A solid is a node in a tree: a basic solid, or solids joined,
  cut, moved, named or smoothed. Making its triangles walks the tree from the top, carrying the
  moves and turns above each node and the part named nearest above it; a basic solid is made as
  finely as the tolerance asks at its size in the world (a ball scaled up is made finer), placed,
  and tagged with its part and the space that part was named in, where its pattern is laid.
- **Outlines turned.** A ball, a cylinder, a cone, a capsule, a torus and a lathe are each an
  outline turned around the y axis: one routine makes them all, smooth across gentle corners and
  sharp across corners of more than 40 degrees, facing straight along the axis where the outline
  meets it gently. A round box is six grids that turn through half of each rounded edge and meet
  at 45 degrees. A tube and a ribbon run straight between their points and round each bend; a
  loft follows a Catmull-Rom curve through its points, cut where it turns or swells; each carries
  its frame along without twisting.
- **Cuts.** `-`, `&` and blends test each edge of one surface against each triangle of the other
  it comes near, once, by exact signs: every point is snapped to a grid a sixteen-millionth of the
  cut's size, coordinates a rounding apart are made one first (so a turned cylinder's cap lies in
  the plane of a box's face), and each sign is a sum of products of whole numbers worked out to
  the last bit. A point exactly on a plane is broken by a tie rule that grows the cutter by a
  vanishing amount (simulation of simplicity), so a cut flush with a face goes through it. Where an
  edge passes through a triangle a point is made for that edge, so both triangles beside it are cut
  at the same point, and each triangle is cut along the lines it crosses into pieces from the
  points it has, with no new ones. Each patch of pieces is then kept or dropped by its winding
  numbers: how many times over the points in front of it lie inside each solid, from the planes it
  borders, or from rays. So a cut solid is as closed as the solids it was cut from, the walls of a
  hollow cut open as a hollow, and a cutter of solids joined with `+` cuts as their union; a
  solid in `a` joined with `+` is cut on its own, since (A + B) - C is (A - C) + (B - C), and a
  cutter's solids cut in turn, since A - (B + C) is A - B - C. Triangles outside the box round
  the other solid are kept as they are.
- **Questions.** Anchors, checks, sheets, colliders and picking ask the triangles through a tree
  of boxes (a bounding volume hierarchy): where a ray first meets them (Moller and Trumbore's
  test), the nearest point (Ericson's), and whether a point is inside, by the signed count of
  faces crossed along three rays, two of which must agree.
- **Simplifying.** Each point keeps the planes of the triangles round it as a quadric (Garland
  and Heckbert, 1997), which bounds how far a point placed there strays from all of them; edges
  are joined into one end, cheapest first, while that stays within the distance, the surface stays
  a surface and no triangle turns over. Points on a seam between parts or an open edge move only
  along it.
- **Surfaces.** `smooth` first remeshes each closed surface (as Botsch and Kobbelt did in 2004):
  long edges are split, short ones joined into a point, edges flipped toward six at each point and
  points moved toward the middle of their neighbors along the surface, sharp edges kept as lines the
  points slide along, at four times the wanted length and then cut finer twice. Then each point a
  ball rolled inside (or outside) the surface cannot reach moves onto the ball, found by Newton
  steps on the distance to the surface as it was, and the result is simplified to half the
  tolerance. `roughen` remeshes the same way to edges a third of the lumps' size, however finely
  or coarsely the solid was made (at most some 200,000 triangles), then moves each point along its
  normal by fractal noise; `grow` moves each point so every face round it moves by the same
  distance.
- **Blends.** `blend:` joins (or cuts) the two solids for real, without the walls of either inside
  the other. The points within `blend` of both surfaces are then remeshed,
  the rest held where they are, and moved onto where the smooth minimum of the signed distances to
  the two solids is zero (Quilez's polynomial smooth minimum; the smooth maximum for a cut or what
  they share), lit by the way that surface faces.
- **A model is data.** A change to a model makes new nodes, not new machine code or shaders, and
  its triangles are made again in milliseconds.

## Not yet

- A blend joins two solids that touch or overlap; two that stay apart only swell toward each
  other, without a bridge between them.
- Solids that touch along a whole line, as a roller resting on a box, meet in edges that four
  faces share when joined into one. A blend of them grows the second by a twentieth of the blend
  first, so the two cross and the round closes; the round's ends, where it meets the faces the
  two share, can be ragged.
- A blend of a long cut (flutes the length of a pillar) remeshes the whole band finely: hundreds
  of thousands of triangles and seconds to make. A plain cut then `smooth` costs a tenth.
- An inset or extrusion of one face.
- That two parts touch or stay apart is measured by `gap`, not yet checked.
- A model that bends at its joints in a game has its patterns at its vertices: close up, its
  pattern's edges are ragged.
- The workshop draws through `lib/engine`, on Windows only for now. The library itself, with
  sheets and checks, runs on Linux too.
