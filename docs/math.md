# The math library

`lib/math` is plain Snail for games and graphics. It comes with `snailc` and is mounted by name:

```toml
libs = ["math"]
```

```snail
use math                             # all of it; or one file, as in use math/vec2

fn main()
    var rng = Rng.seeded(7)
    var pos = Vec2(100.0, 100.0)
    pos += rng.direction() * 5.0
    print("{pos.x:.1} {pos.y:.1}, {pos.length:.1} from the corner")
```

Everything works in `f32` but `Vec2d` and `FftPlan`, which work in `f64`. Methods that take no
arguments read like fields: `v.length`, `v.normalized`. The library is not yet stable; its
interfaces may change between releases.

| File | What it holds |
|---|---|
| `scalar` | `Pi`, `Tau`, `Ln2`, `MaxF32`; `lerp`, `inverse_lerp`, `remap`, `saturate`, `smoothstep`, `fract`, `sign`, `radians`, `degrees`, `wrap_angle`, `angle_diff`, `move_toward`, `approx`, `is_finite` |
| `vec2` | `Vec2` with `+ - * /` (by a vector or an `f32`), `dot`, `cross`, `length`, `normalized`, `angle`, `rotated`, `perp`, `lerp`, `distance`, `move_toward`, `limited`, `min`, `max`, `abs`, `reflect`; `Vec2.from_angle(a)` |
| `vec3`, `vec4` | `Vec3` (right-handed, y up, forward is -z) and `Vec4`, with the same operators and methods where they apply, and `cross` |
| `quat` | `Quat` rotations: `axis_angle`, `euler`, `between`, `look_rotation`, `rotate`, `slerp`, `nlerp`, `q * v`, `yaw`; `to_scaled_angle_axis` and `Quat.from_scaled_angle_axis`, a turn as one vector (axis times angle), as angular velocity is |
| `mat4` | `Mat4`, column-major as HLSL reads it: `translation`, `scaling`, `rotation`, `trs`, `perspective`, `orthographic`, `screen` (pixels, y down), `look_at`, `inverse`, `m * v`, `a * b`. Projections are reverse-Z |
| `color` | `Color` (0 to 1 channels); `rgb(r, g, b)` and `rgba` from 0 to 255; `Color.rgb(r, g, b)` from 0 to 1; `Color.hex(0x336699)`; `with_alpha`, `lerp`, `bytes` |
| `random` | `Rng`, the PCG32 generator, the same on every machine for a seed: `float`, `range`, `int_range`, `below`, `chance`, `direction`, `in_circle`, `unit_vector`. A zeroed `Rng` works. `hash_u32`, `hash2`, `hash3`, `hash_float` mix numbers without state |
| `noise` | Value noise from 0 to 1: `noise2`, `noise3`, `fbm2`, `fbm3` (octaves of finer detail), `warped2`; cellular (Worley) noise `cellular2`, `cellular3`, the distance to the nearest of a scatter of points, which draws cells; each takes an optional seed and needs no setup |
| `motion` | Frame-rate independent `damp`, `damp2`, `damp3`; critically damped springs `spring`, `spring2`, `spring3`; easing `ease_in`, `ease_out`, `ease_in_out`, `ease_out_back`, `ease_out_elastic`, `ease_out_bounce` |
| `timer` | `Timer.every(seconds)`, whose `tick(dt)` is true once each interval, at the same average rate at any frame rate; `restart` waits a whole interval again |
| `curve` | `catmull_rom` (for `f32`, `catmull_rom2`, `catmull_rom3`), `quadratic_bezier`, `cubic_bezier` |
| `shapes` | `Rect` (`contains`, which `p in r` calls, `overlaps`, `closest`, `center`, `expanded`, `Rect.centered`); `circles_overlap`, `circle_overlaps_rect`, `circle_push` |
| `grid` | `SpatialGrid`: rebuilt each frame with `clear` and `add(id, pos)`, then `query(center, radius, &found)` and `nearest(center, radius)` find what is close without checking everything |
| `geometry` | `Aabb` (`empty`, `around`, `grow`, `union`, `contains` (`p in box`), `overlaps`, `transformed` by a `Mat4`), `Plane` (`through`, `distance`), `Ray` (`at`, and `Ray.from_screen(view_projection, point, size)`, the ray under the mouse); `ray_plane`, `ray_sphere`, `ray_aabb`, `ray_triangle`, each the distance along the ray to the first hit or -1; `Frustum` from a view projection matrix, with `sees_sphere` and `sees_box` |
| `vec2d` | `Vec2d`, a 2D vector in `f64` for sums `f32` would round away: `+ - *`, `dot`, `cross`, `length`, `normalized`, `single` (to `Vec2`) |
| `fft` | `FftPlan`: a complex FFT of a power-of-two size in `f64`, `forward` and `inverse` in place, its sines worked out once in `init` |

Damping and springs take a halflife: the time in seconds the distance to the target takes to
halve. `damp(x, target, 0.1, dt)` closes half the gap every tenth of a second at any frame rate.

A spatial grid keeps collision checks cheap when there are many things on screen:

```snail
var grid: SpatialGrid                # cells of 64 units unless SpatialGrid.of(size)
var near: [..]int
grid.clear()
for i, e in enemies
    grid.add(i, e.pos)
for b in bullets
    near.clear()
    grid.query(b.pos, 16.0, &near)
    for i in near
        enemies[i].hp -= 1
```
