// Draws a sculpted solid straight from its field (lib/sculpt/pack.snail), with no triangles: each
// pixel marches its ray through the grid block by block, and through a block that holds surface
// by the block's own pruned steps, until the field is under half a pixel. The same field then
// gives the surface's normal, the mix of its parts' colors, its shadow and how open it is to the
// sky. A floor with rulers lies under the model, and up to eight markers (picked points, problems)
// are drawn as balls. lib/sculpt's PackedField.trace is this march on the CPU.

struct Step
{
    float4 r0;      // a row of the matrix to the solid's own frame, and its offset
    float4 r1;
    float4 r2;
    float4 size;    // the solid's measures, and how round it is
    float4 extra;   // how much a unit of its own distance is worth, a blend's amount
    uint4 info;     // its kind, its part plus one, how many values it takes
};

struct Part
{
    float4 color;   // linear
    float4 look;    // roughness, metalness, glow, the pattern's kind
    float4 pattern; // the pattern's color, linear, and the size of its features
};

StructuredBuffer<Step> steps : register(t0, space2);
StructuredBuffer<uint2> blocks : register(t1, space2);
StructuredBuffer<Part> parts : register(t2, space2);
StructuredBuffer<float2> points : register(t3, space2);

// A body of a model with joints (lib/sculpt/bodies.snail), drawn when mode_info.x is 1.
struct Body
{
    float4 r0;      // the matrix from world space into the body's space as posed, by rows
    float4 r1;
    float4 r2;
    float4 sphere;  // a ball around its solids in its own space
    float4 world;   // that ball in world space
    float4 extra;   // how much a unit of its distance is worth in world space; the blend that joins it
    uint4 info;     // its solids' index in `protos`, and 1 if it has solids
};

StructuredBuffer<Body> bodies : register(t4, space2);

// The grid's chunks (lib/sculpt/pack.snail): each chunk's first entry in `blocks`, Inside, or
// EmptyChunk plus how many chunks away the nearest that is not empty is.
StructuredBuffer<uint> chunks : register(t5, space2);

// A scattered solid packed in its own space (lib/sculpt/pack.snail's PackedProto), and a scatter's
// layout (PackedScatterInfo).
struct Proto
{
    float4 grid;    // its grid's smallest corner, and a block's edge
    uint4 info;     // its blocks a side, a chunk's blocks a side, its first chunk
};

struct ScatterInfo
{
    float4 spacing; // the cells' size, and how far every copy stays inside its cell
    float4 shape;   // the smallest and largest scale, the jitter, 1 if copies turn
    uint4 counts;   // the cells along x, y and z, and the seed
    uint4 first;    // its first solid in `protos`, and how many it picks among
};

StructuredBuffer<Proto> protos : register(t6, space2);
StructuredBuffer<ScatterInfo> scatters : register(t7, space2);

cbuffer FieldViewUniforms : register(b0, space3)
{
    float4 eye;         // xyz the eye; w tan of half the vertical field of view
    float4 forward;     // xyz; w the picture's width over its height
    float4 right;       // xyz; w the picture's height in pixels
    float4 up;          // xyz; w the height the view shows when it is flat (orthographic), or 0
    float4 grid;        // xyz the grid's smallest corner; w the edge of a block
    uint4 grid_info;    // x blocks along each axis; y 1 when there is a model; z how it is drawn: 0 lit,
                        // 1 parts in flat colors, 2 toon, 3 clay;
                        // w 1 for a quick picture, without shadows, while the view moves
    float4 sun;         // xyz toward the sun; w how soft its shadow is
    float4 floor_at;    // x the floor's height; y the rulers' spacing; z how far the floor reaches; w 1 to draw it
    uint4 mode_info;    // x 0 for a grid of blocks, 1 for bodies; y how many bodies; z the blocks
                        // along each side of a chunk; w how many parts, after which `parts` holds
                        // the spaces they were named in
    float4 markers[8];  // xyz a marker's middle, w its radius (0 for none)
    float4 marker_colors[8];
};

static const uint Ball = 0;
static const uint Box = 1;
static const uint Limb = 2;
static const uint Cylinder = 3;
static const uint Cone = 4;
static const uint Torus = 5;
static const uint Strip = 6;
static const uint Slab = 7;
static const uint Lathe = 8;
static const uint ScatterKind = 9;
static const uint Ellipsoid = 10;
static const uint Union = 20;
static const uint Subtract = 21;
static const uint Intersect = 22;
static const uint Grow = 23;
static const uint Shell = 24;
static const uint Negate = 25;
static const uint Inside = 0xFFFFFFFF;
static const uint Split = 0xFFFFFFFE;
static const uint EmptyChunk = 0x80000000;
static const int SplitCells = 4;

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// A corner of one triangle large enough to cover the picture, from the vertex number alone.
FullscreenOut field_vs(uint id : SV_VertexID)
{
    FullscreenOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

// ---- The basic solids, each in its own frame (lib/sculpt/distance.snail) ---------------------

// The distance from `p` to the ellipsoid around the origin with `radii`: the root of the nearest
// point's equation, as lib/sculpt/distance.snail ellipsoid_distance finds it, step for step.
float ellipsoid_distance(float3 p, float3 radii)
{
    float unit = min(radii.x, min(radii.y, radii.z));
    float3 e = radii / unit;
    float3 y = max(abs(p) / unit, 1.0e-5);
    float3 apart = e * e - 1.0;
    float3 q = e * y;
    float3 r = y / e;
    bool outside = dot(r, r) > 1.0;
    float widest = max(apart.x, max(apart.y, apart.z));
    float low = max(max(q.x - apart.x, q.y - apart.y), max(q.z - apart.z, length(q) - widest));
    float high = 1.0;
    if (outside)
    {
        low = max(low, 1.0);
        high = length(q);
    }
    high = max(high, low);
    [loop] for (int halving = 0; halving < 6; halving++)
    {
        float middle = sqrt(low * high);
        float3 u = q / (middle + apart);
        if (dot(u, u) > 1.0) low = middle;
        else high = middle;
    }
    float s = low;
    [loop] for (int refine = 0; refine < 3; refine++)
    {
        float3 w = 1.0 / (s + apart);
        float3 u = q * w;
        float sum = dot(u, u);
        s = min(s + sum * (sqrt(sum) - 1.0) / dot(u * u, w), high);
    }
    float away = abs(s - 1.0) * length(y / (s + apart)) * unit;
    return outside ? away : -away;
}

float box_distance(float3 p, float3 half_size, float round)
{
    float3 q = abs(p) - (half_size - round);
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - round;
}

float limb_distance(float3 p, float r0, float r1, float height)
{
    float slope = (r0 - r1) / height;
    float rise = sqrt(1.0 - slope * slope);
    float across = length(p.xz);
    float along = across * -slope + p.y * rise;
    if (along < 0.0) return length(float2(across, p.y)) - r0;
    if (along > rise * height) return length(float2(across, p.y - height)) - r1;
    return across * rise + p.y * slope - r0;
}

float cylinder_distance(float3 p, float radius, float half_height, float round)
{
    float across = length(p.xz) - (radius - round);
    float along = abs(p.y) - (half_height - round);
    return min(max(across, along), 0.0) + length(max(float2(across, along), 0.0)) - round;
}

float cone_distance(float3 p, float r0, float r1, float half_height)
{
    float across = length(p.xz);
    float cap_radius = p.y < 0.0 ? r0 : r1;
    float cap_x = across - min(across, cap_radius);
    float cap_y = abs(p.y) - half_height;
    float side_x = r1 - r0;
    float side_y = 2.0 * half_height;
    float t = saturate(((r1 - across) * side_x + (half_height - p.y) * side_y) / (side_x * side_x + side_y * side_y));
    float slant_x = across - r1 + side_x * t;
    float slant_y = p.y - half_height + side_y * t;
    bool inside = slant_x < 0.0 && cap_y < 0.0;
    float nearest = min(cap_x * cap_x + cap_y * cap_y, slant_x * slant_x + slant_y * slant_y);
    return inside ? -sqrt(nearest) : sqrt(nearest);
}

float torus_distance(float3 p, float major, float minor)
{
    return length(float2(length(p.xz) - major, p.y)) - minor;
}

float hull_distance(float across, float y, float r0, float r1, float height)
{
    float slope = (r0 - r1) / height;
    float rise = sqrt(1.0 - slope * slope);
    float along = across * -slope + y * rise;
    if (along < 0.0) return length(float2(across, y)) - r0;
    if (along > rise * height) return length(float2(across, y - height)) - r1;
    return across * rise + y * slope - r0;
}

float strip_distance(float3 p, float r0, float r1, float len, float half_thickness)
{
    float flat_part = hull_distance(abs(p.x), p.y, r0, r1, len);
    float off = abs(p.z) - half_thickness;
    return min(max(flat_part, off), 0.0) + length(max(float2(flat_part, off), 0.0));
}

float smooth_min(float a, float b, float k)
{
    if (k <= 0.0) return min(a, b);
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

float smooth_max(float a, float b, float k)
{
    return -smooth_min(-a, -b, k);
}

float blend_share(float a, float b, float k)
{
    if (k <= 0.0) return 0.0;
    float h = max(k - abs(a - b), 0.0) / k;
    return h * h * 0.5;
}

// The distance from `p` to the closed outline of `count` points from `first`, negative inside.
// With `on_axis`, edges along x = 0 bound the shape but are not its surface, as for a lathe.
float outline_distance(float2 p, uint first, uint count, bool on_axis)
{
    float nearest = 1e30;
    float sign_of = 1.0;
    uint j = first + count - 1;
    [loop] for (uint i = first; i < first + count; i++)
    {
        float2 vi = points[i];
        float2 vj = points[j];
        float2 edge = vj - vi;
        float2 to = p - vi;
        if (!(on_axis && vi.x == 0.0 && vj.x == 0.0))
        {
            float along = saturate(dot(to, edge) / max(dot(edge, edge), 1e-20));
            float2 off = to - edge * along;
            nearest = min(nearest, dot(off, off));
        }
        bool above = p.y >= vi.y;
        bool below = p.y < vj.y;
        bool left = edge.x * to.y > edge.y * to.x;
        if ((above && below && left) || (!above && !below && !left)) sign_of = -sign_of;
        j = i;
    }
    return sign_of * sqrt(nearest);
}

float slab_distance(float3 p, uint first, uint count, float half_thickness, float round)
{
    float flat_part = outline_distance(p.xy, first, count, false) + round;
    float off = abs(p.z) - (half_thickness - round);
    return min(max(flat_part, off), 0.0) + length(max(float2(flat_part, off), 0.0)) - round;
}

// The distance from `p` to a basic solid other than a scatter, in its own frame `q`.
float base_leaf_distance(Step s, float3 p)
{
    float3 q = float3(dot(s.r0.xyz, p) + s.r0.w, dot(s.r1.xyz, p) + s.r1.w, dot(s.r2.xyz, p) + s.r2.w);
    float own = 0.0;
    uint kind = s.info.x;
    if (kind == Ball) own = length(q) - s.size.x;
    else if (kind == Ellipsoid) own = ellipsoid_distance(q, s.size.xyz);
    else if (kind == Box) own = box_distance(q, s.size.xyz, s.size.w);
    else if (kind == Limb) own = limb_distance(q, s.size.x, s.size.y, s.size.z);
    else if (kind == Cylinder) own = cylinder_distance(q, s.size.x, s.size.y, s.size.w);
    else if (kind == Cone) own = cone_distance(q, s.size.x, s.size.y, s.size.z);
    else if (kind == Torus) own = torus_distance(q, s.size.x, s.size.y);
    else if (kind == Strip) own = strip_distance(q, s.size.x, s.size.y, s.size.z, s.size.w);
    else if (kind == Slab) own = slab_distance(q, s.info.w, (uint)s.extra.z, s.size.x, s.size.w);
    else if (kind == Lathe) own = outline_distance(float2(length(q.xz), q.y), s.info.w, (uint)s.extra.z, true);
    return own * s.extra.x;
}

float combine(Step s, float a, float b)
{
    uint kind = s.info.x;
    float amount = s.extra.y;
    if (kind == Union) return smooth_min(a, b, amount);
    if (kind == Subtract) return smooth_max(a, -b, amount);
    if (kind == Intersect) return smooth_max(a, b, amount);
    if (kind == Grow) return a - amount;
    if (kind == Shell) return max(a, -a - amount);
    if (kind == Negate) return -a;
    return a;
}

// ---- Scatters (lib/sculpt/scatter.snail) ------------------------------------------------------

static const int StackRoom = 16;

uint mix_bits(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    x ^= x >> 16;
    return x;
}

float unit_of(uint h)
{
    return (float)(h >> 8) * (1.0 / 16777216.0);
}

// Where a point of a scatter's own space falls: the point in its cell's copy's own space, how far
// it is from a face with a cell beyond it, the copy's scale and which solid it is.
struct Place
{
    float3 local;
    float face;
    float size;
    uint variant;
};

Place scatter_place(ScatterInfo info, float3 p)
{
    Place place;
    place.face = 1e30;
    int3 index = int3(0, 0, 0);
    float3 mids = float3(0.0, 0.0, 0.0);
    [unroll] for (int axis = 0; axis < 3; axis++)
    {
        int n = (int)info.counts[axis];
        if (n <= 1) continue;
        float half_n = (n - 1) * 0.5;
        int i = clamp((int)round(p[axis] / info.spacing[axis] + half_n), 0, n - 1);
        index[axis] = i;
        mids[axis] = (i - half_n) * info.spacing[axis];
        if (i > 0) place.face = min(place.face, p[axis] - (mids[axis] - info.spacing[axis] * 0.5));
        if (i < n - 1) place.face = min(place.face, mids[axis] + info.spacing[axis] * 0.5 - p[axis]);
    }
    uint h = mix_bits(info.counts.w + 0x9e3779b9u * (uint)(index.x + 1));
    h = mix_bits(h + 0x85ebca6bu * (uint)(index.y + 1));
    h = mix_bits(h + 0xc2b2ae35u * (uint)(index.z + 1));
    float a = unit_of(mix_bits(h + 1));
    float b = unit_of(mix_bits(h + 2));
    float c = unit_of(mix_bits(h + 3));
    float d = unit_of(mix_bits(h + 4));
    float jx = info.counts.x > 1 ? (a * 2.0 - 1.0) * info.shape.z * info.spacing.x : 0.0;
    float jz = info.counts.z > 1 ? (b * 2.0 - 1.0) * info.shape.z * info.spacing.z : 0.0;
    float turn = info.shape.w > 0.5 ? c * 6.28318530718 : 0.0;
    place.size = info.shape.x + (info.shape.y - info.shape.x) * d;
    place.variant = mix_bits(h + 5) % info.first.y;
    float3 moved = p - mids - float3(jx, 0.0, jz);
    float co = cos(turn);
    float si = sin(turn);
    place.local = float3(co * moved.x - si * moved.z, moved.y, si * moved.x + co * moved.z) / place.size;
    return place;
}

// How far `p`, inside the cube of edge `edge` from `low`, is from the cube's nearest face.
float inner_reach(float3 p, float3 low, float edge)
{
    float3 a = p - low;
    float3 b = low + edge - p;
    return max(min(min(a.x, a.y), min(min(a.z, b.x), min(b.y, b.z))), 0.0);
}

// The value at `p` of steps that hold no scatter.
float run_base_steps(uint first, uint count, float3 p)
{
    float stack[StackRoom];
    int top = 0;
    [loop] for (uint i = first; i < first + count; i++)
    {
        Step s = steps[i];
        if (s.info.z == 0)
        {
            stack[top] = base_leaf_distance(s, p);
            top++;
        }
        else if (s.info.z == 1)
            stack[top - 1] = combine(s, stack[top - 1], 0.0);
        else
        {
            top--;
            stack[top - 1] = combine(s, stack[top - 1], stack[top]);
        }
    }
    return stack[0];
}

// The entry of the cell of scattered solid `index` that holds `q`, or a bound where it holds none:
// `steps_first` and `steps_count` give its steps when `crossed`.
float proto_cell(uint index, float3 q, out bool crossed, out uint steps_first, out uint steps_count)
{
    crossed = false;
    steps_first = 0;
    steps_count = 0;
    Proto pr = protos[index];
    float edge = pr.grid.w;
    int n = (int)pr.info.x;
    int side = (int)pr.info.y;
    float3 rel = q - pr.grid.xyz;
    float size = edge * n;
    float3 out_by = max(max(-rel, rel - size), 0.0);
    if (any(out_by > 0.0)) return length(out_by) + edge * 0.25;
    int3 c = clamp(int3(floor(rel / edge)), 0, n - 1);
    int per = n / side;
    int3 k = c / side;
    uint top = chunks[pr.info.z + (k.z * per + k.y) * per + k.x];
    if (top >= EmptyChunk)
    {
        float inner = max(inner_reach(rel, float3(k * side) * edge, edge * side), edge * 0.25);
        if (top == Inside) return -inner;
        return inner + max((float)(top - EmptyChunk) - 1.0, 0.0) * edge * side;
    }
    int3 r = c - k * side;
    uint2 b = blocks[top + (r.z * side + r.y) * side + r.x];
    float3 block_low = float3(c) * edge;
    if (b.y == 0) return max(inner_reach(rel, block_low, edge), edge * 0.25) + max((float)b.x - 1.0, 0.0) * edge;
    if (b.y == Inside) return -max(inner_reach(rel, block_low, edge), edge * 0.25);
    if (b.y == Split)
    {
        float small = edge / SplitCells;
        int3 sc = clamp(int3(floor((rel - block_low) / small)), 0, SplitCells - 1);
        uint2 sb = blocks[b.x + (sc.z * SplitCells + sc.y) * SplitCells + sc.x];
        float3 sub_low = block_low + float3(sc) * small;
        if (sb.y == 0) return max(inner_reach(rel, sub_low, small), edge * 0.25);
        if (sb.y == Inside) return -max(inner_reach(rel, sub_low, small), edge * 0.25);
        b = sb;
    }
    crossed = true;
    steps_first = b.x;
    steps_count = b.y;
    return 0.0;
}

// The least a ray may step through a copy's empty cell: about a pixel where the ray is, set by
// the march before it asks for a value. A copy's empty cell only promises the surface is a
// quarter of a block away, which far off is less than a pixel, and a march would stop there as
// if on the surface; stepping a pixel skips only what is too small to see (cone marching).
static float pixel_floor = 0.0;

// The point `p` of a scatter's own space in the own space of the copy in cell `c`, with that
// copy's scale and solid (lib/sculpt/scatter.snail's scatter_copy).
float3 scatter_copy(ScatterInfo info, float3 p, int3 c, out float size, out uint variant)
{
    uint h = mix_bits(info.counts.w + 0x9e3779b9u * (uint)(c.x + 1));
    h = mix_bits(h + 0x85ebca6bu * (uint)(c.y + 1));
    h = mix_bits(h + 0xc2b2ae35u * (uint)(c.z + 1));
    float a = unit_of(mix_bits(h + 1));
    float b = unit_of(mix_bits(h + 2));
    float t = unit_of(mix_bits(h + 3));
    float d = unit_of(mix_bits(h + 4));
    float jx = info.counts.x > 1 ? (a * 2.0 - 1.0) * info.shape.z * info.spacing.x : 0.0;
    float jz = info.counts.z > 1 ? (b * 2.0 - 1.0) * info.shape.z * info.spacing.z : 0.0;
    float turn = info.shape.w > 0.5 ? t * 6.28318530718 : 0.0;
    size = info.shape.x + (info.shape.y - info.shape.x) * d;
    variant = mix_bits(h + 5) % info.first.y;
    float3 middle = (float3(c) - (float3(info.counts.xyz) - 1.0) * 0.5) * info.spacing.xyz;
    float3 moved = p - middle - float3(jx, 0.0, jz);
    float co = cos(turn);
    float si = sin(turn);
    return float3(co * moved.x - si * moved.z, moved.y, si * moved.x + co * moved.z) / size;
}

// The value of the copy of scatter `info` in cell `c` at `p`, a point of the scatter's own space.
// Where the copy's grid only bounds it, the value is at least `pixel_floor`.
float copy_value(ScatterInfo info, float3 p, int3 c)
{
    float size;
    uint variant;
    float3 local = scatter_copy(info, p, c, size, variant);
    bool crossed;
    uint first;
    uint count;
    float v = proto_cell(info.first.x + variant, local, crossed, first, count);
    if (crossed) return run_base_steps(first, count, local) * size;
    return max(v * size, pixel_floor);
}


// The value of scatter `index` at `q`, a point of its own space (lib/sculpt/scatter.snail's
// scatter_value): the copy in its cell, the copies across the nearer faces and corners where they
// could be nearer, and beyond those how far every other copy keeps at least.
float scatter_value(uint index, float3 q)
{
    ScatterInfo info = scatters[index];
    int3 cell = int3(0, 0, 0);
    int3 side = int3(0, 0, 0);
    float3 near_face = float3(1e30, 1e30, 1e30);
    float3 far_face = float3(1e30, 1e30, 1e30);
    [unroll] for (int axis = 0; axis < 3; axis++)
    {
        int n = (int)info.counts[axis];
        if (n <= 1) continue;
        float half_n = (n - 1) * 0.5;
        int i = clamp((int)round(q[axis] / info.spacing[axis] + half_n), 0, n - 1);
        cell[axis] = i;
        float middle = (i - half_n) * info.spacing[axis];
        float low = i > 0 ? q[axis] - (middle - info.spacing[axis] * 0.5) : 1e30;
        float high = i < n - 1 ? middle + info.spacing[axis] * 0.5 - q[axis] : 1e30;
        if (low >= 1e30 && high >= 1e30) continue;
        side[axis] = low <= high ? -1 : 1;
        near_face[axis] = min(low, high);
        far_face[axis] = max(low, high);
    }
    float margin = info.spacing.w;
    // The cell's own copy. A face is crossed where that copy is further than the face and the
    // margin; every copy not looked at keeps at least `bound` away.
    float best = copy_value(info, q, cell);
    float bound = 1e30;
    uint cross = 0;
    [unroll] for (int a = 0; a < 3; a++)
    {
        if (far_face[a] < 1e30) bound = min(bound, far_face[a] + margin);
        if (side[a] == 0) continue;
        if (best > near_face[a] + margin)
        {
            cross |= 1u << a;
            bound = min(bound, near_face[a] + info.spacing[a] + margin);
        }
        else
            bound = min(bound, near_face[a] + margin);
    }
    // The copies across the crossed faces and the corners between them, from one call in a loop.
    // (A shader copies a function into every place it is called, so one place keeps it small.)
    [loop] for (uint m = 1; m < 8; m++)
    {
        if ((m & cross) != m) continue;
        int3 c = cell + int3((m & 1) != 0 ? side.x : 0, (m & 2) != 0 ? side.y : 0, (m & 4) != 0 ? side.z : 0);
        best = min(best, copy_value(info, q, c));
    }
    return min(best, bound);
}

// The value of a body's solids at `q`, a point of its own space, worth `scale` in world space: its
// grid's steps, or where its grid only bounds it, at least `pixel_floor`.
float body_value(uint index, float3 q, float scale)
{
    bool crossed;
    uint first;
    uint count;
    float v = proto_cell(index, q, crossed, first, count);
    if (crossed) return run_base_steps(first, count, q) * scale;
    return max(v * scale, pixel_floor);
}

float leaf_distance(Step s, float3 p)
{
    if (s.info.x != ScatterKind) return base_leaf_distance(s, p);
    float3 q = float3(dot(s.r0.xyz, p) + s.r0.w, dot(s.r1.xyz, p) + s.r1.w, dot(s.r2.xyz, p) + s.r2.w);
    return scatter_value(s.info.w, q) * s.extra.x;
}

// ---- The field, block by block ------------------------------------------------------------------

// The value of the steps of block (`first`, `count`) at `p`.
float run_steps(uint first, uint count, float3 p)
{
    float stack[StackRoom];
    int top = 0;
    [loop] for (uint i = first; i < first + count; i++)
    {
        Step s = steps[i];
        if (s.info.z == 0)
        {
            stack[top] = leaf_distance(s, p);
            top++;
        }
        else if (s.info.z == 1)
            stack[top - 1] = combine(s, stack[top - 1], 0.0);
        else
        {
            top--;
            stack[top - 1] = combine(s, stack[top - 1], stack[top]);
        }
    }
    return stack[0];
}

// The entry of the smallest block that holds `q`, a point measured from the grid's corner, which
// must lie in the grid: the grid's block, or one of the smaller blocks it is cut into. `low` and
// `size` give that block's smallest corner, from the grid's corner, and its edge.
uint2 cell_of(float3 q, out float3 low, out float size)
{
    int count = (int)grid_info.x;
    int side = (int)mode_info.z;
    int per = count / side;
    int3 c = clamp(int3(floor(q / grid.w)), 0, count - 1);
    int3 k = c / side;
    uint top = chunks[(k.z * per + k.y) * per + k.x];
    if (top >= EmptyChunk)
    {
        // A chunk all empty or all inside is one cell.
        low = float3(k * side) * grid.w;
        size = grid.w * side;
        return top == Inside ? uint2(0, Inside) : uint2(top - EmptyChunk, 0);
    }
    int3 r = c - k * side;
    uint2 b = blocks[top + (r.z * side + r.y) * side + r.x];
    low = float3(c) * grid.w;
    size = grid.w;
    if (b.y == Split)
    {
        float small = grid.w / SplitCells;
        int3 s = clamp(int3(floor((q - low) / small)), 0, SplitCells - 1);
        b = blocks[b.x + (s.z * SplitCells + s.y) * SplitCells + s.x];
        low += float3(s) * small;
        size = small;
    }
    return b;
}

// True when `p` is inside the grid.
bool in_grid(float3 p)
{
    float3 q = (p - grid.xyz) / grid.w;
    return all(q >= 0.0) && all(q < (float)grid_info.x);
}

// The field's value at `p` in a block that holds surface; far away in a block that holds none and
// outside the grid, and inside in a block that is all solid. For normals and for how open a point
// is, which look only close around the surface.
float grid_field_at(float3 p)
{
    if (!in_grid(p)) return 1e10;
    float3 low;
    float size;
    uint2 b = cell_of(p - grid.xyz, low, size);
    if (b.y == Inside) return -size;
    if (b.y == 0) return 1e10;
    return run_steps(b.x, b.y, p);
}

// A walk of a ray through the grid, block by block.
struct Walk
{
    float near;
    float far;
};

// Clips the ray to the grid's cube; far is under near when it misses.
Walk enter_grid(float3 origin, float3 direction, float reach)
{
    Walk w;
    float size = grid.w * grid_info.x;
    float3 from = origin - grid.xyz;
    float3 safe = select(abs(direction) < 1e-12, 1e-12, direction);
    float3 t0 = -from / safe;
    float3 t1 = (size - from) / safe;
    float3 lo = min(t0, t1);
    float3 hi = max(t0, t1);
    w.near = max(max(lo.x, max(lo.y, lo.z)), 0.0);
    w.far = min(min(hi.x, min(hi.y, hi.z)), reach);
    return w;
}

// How far along the ray it meets the surface, or -1: block by block, marching each block that
// holds surface by its own steps. A hit is where the field is under `spread` times how far along
// it is, half a pixel.
// Notes in `graze` whether the ray passes close to a surface and away again, for an outline: `near`
// while it is within about a pixel, and `edge` once it has left such a pass.
struct Graze
{
    bool near;
    bool edge;
};

void watch(inout Graze graze, float d, float along, float spread)
{
    float pixels = d / max(spread * along, 1e-9);
    if (pixels < 3.0) graze.near = true;
    else if (graze.near && pixels > 4.5)
    {
        graze.edge = true;
        graze.near = false;
    }
}

float grid_march(float3 origin, float3 direction, float reach, float spread, inout Graze graze)
{
    Walk w = enter_grid(origin, direction, reach);
    if (w.near >= w.far) return -1.0;
    float along = w.near + grid.w * 0.001;
    float3 from = origin - grid.xyz;
    float3 safe = select(abs(direction) < 1e-12, 1e-12, direction);
    int budget = 500;
    float last = 1e30;
    [loop] while (along < w.far && budget > 0)
    {
        float3 low;
        float size;
        uint2 b = cell_of(from + direction * along, low, size);
        float3 face = low + select(direction > 0.0, size, 0.0);
        float3 exits = select(abs(direction) < 1e-12, 1e30, (face - from) / safe);
        float leave = max(min(w.far, min(exits.x, min(exits.y, exits.z))), along);
        float nudge = size * 0.001;
        budget--;
        if (b.y == Inside) return along;
        if (b.y > 0)
        {
            [loop] while (along <= leave && budget > 0)
            {
                pixel_floor = (spread * along + grid.w * 0.0005) * 1.25;
                float d = run_steps(b.x, b.y, origin + direction * along);
                budget--;
                last = d;
                if (d < spread * along + grid.w * 0.0005) return along;
                watch(graze, d, along, spread);
                along = min(along + d, leave + nudge);
            }
        }
        else
        {
            last = 1e30;
            along = leave + nudge;
        }
    }
    // A ray that ran out of steps creeping along a crowd of thin things (grass, fur) is taken to
    // have met them where it ended, when it ended within a few pixels of them, rather than to have
    // passed through to the sky.
    if (budget <= 0 && last < (spread * along + grid.w * 0.0005) * 6.0) return along;
    return -1.0;
}

// How much of the sun reaches `origin`: 0 in full shadow, 1 in the open, soft where its ray
// passes close to the surface.
float grid_sunlight(float3 origin, float3 direction, float reach)
{
    Walk w = enter_grid(origin, direction, reach);
    if (w.near >= w.far) return 1.0;
    float along = w.near + grid.w * 0.001;
    float3 from = origin - grid.xyz;
    float3 safe = select(abs(direction) < 1e-12, 1e-12, direction);
    float lit = 1.0;
    float soft = sun.w;
    float close = grid.w * 0.002;
    int budget = 160;
    [loop] while (along < w.far && budget > 0)
    {
        float3 low;
        float size;
        uint2 b = cell_of(from + direction * along, low, size);
        float3 face = low + select(direction > 0.0, size, 0.0);
        float3 exits = select(abs(direction) < 1e-12, 1e30, (face - from) / safe);
        float leave = max(min(w.far, min(exits.x, min(exits.y, exits.z))), along);
        float nudge = size * 0.001;
        budget--;
        if (b.y == Inside) return 0.0;
        if (b.y > 0)
        {
            [loop] while (along <= leave && budget > 0)
            {
                // A soft shadow only tells apart what is nearer than its own softness there.
                pixel_floor = max(close * 1.25, soft * along);
                float d = run_steps(b.x, b.y, origin + direction * along);
                budget--;
                if (d < close) return 0.0;
                lit = min(lit, d / (soft * along));
                along = min(along + max(d, close), leave + nudge);
            }
        }
        else
            along = leave + nudge;
    }
    return saturate(lit);
}

// ---- Bodies -------------------------------------------------------------------------------------

// The value of a model with joints at `p`: its bodies joined in order, each blended with those
// before it by its own blend. A body whose ball is further than the union so far plus its blend
// cannot change it and is skipped.
float bodies_at(float3 p)
{
    float joined = 1e10;
    [loop] for (uint i = 0; i < mode_info.y; i++)
    {
        Body b = bodies[i];
        if (b.info.y == 0) continue;
        float3 q = float3(dot(b.r0.xyz, p) + b.r0.w, dot(b.r1.xyz, p) + b.r1.w, dot(b.r2.xyz, p) + b.r2.w);
        float bound = (length(q - b.sphere.xyz) - b.sphere.w) * b.extra.x;
        if (bound >= joined + b.extra.y) continue;
        joined = smooth_min(joined, body_value(b.info.x, q, b.extra.x), b.extra.y);
    }
    return joined;
}

// Where the ray first and last meets the bodies' balls, in `near` and `far`; far under 0 when it
// meets none.
void bodies_span(float3 origin, float3 direction, out float near, out float far)
{
    near = 1e30;
    far = -1.0;
    [loop] for (uint i = 0; i < mode_info.y; i++)
    {
        float4 ball = bodies[i].world;
        if (bodies[i].info.y == 0) continue;
        float3 to = origin - ball.xyz;
        float b = dot(to, direction);
        float h = b * b - (dot(to, to) - ball.w * ball.w);
        if (h < 0.0) continue;
        h = sqrt(h);
        near = min(near, -b - h);
        far = max(far, -b + h);
    }
}

// How far along the ray it meets a model with joints, or -1, by sphere tracing.
float bodies_march(float3 origin, float3 direction, float spread, inout Graze graze)
{
    float near;
    float far;
    bodies_span(origin, direction, near, far);
    if (far < 0.0) return -1.0;
    float along = max(near, 0.0);
    [loop] for (int i = 0; i < 300 && along <= far; i++)
    {
        pixel_floor = (spread * along + grid.w * 0.0005) * 1.25;
        float d = bodies_at(origin + direction * along);
        if (d < spread * along + grid.w * 0.0005) return along;
        watch(graze, d, along, spread);
        along += d;
    }
    return -1.0;
}

// How much of the sun reaches `origin` past a model with joints.
float bodies_sunlight(float3 origin, float3 direction, float reach)
{
    float lit = 1.0;
    float along = grid.w * 0.01;
    float close = grid.w * 0.002;
    [loop] for (int i = 0; i < 96 && along < reach; i++)
    {
        pixel_floor = max(close * 1.25, sun.w * along);
        float d = bodies_at(origin + direction * along);
        if (d < close) return 0.0;
        lit = min(lit, d / (sun.w * along));
        along += max(d, close);
    }
    return saturate(lit);
}

// ---- Either kind of model -----------------------------------------------------------------------

bool with_bodies() { return mode_info.x == 1; }

float field_at(float3 p)
{
    return with_bodies() ? bodies_at(p) : grid_field_at(p);
}

float march(float3 origin, float3 direction, float reach, float spread, inout Graze graze)
{
    return with_bodies() ? bodies_march(origin, direction, spread, graze) : grid_march(origin, direction, reach, spread, graze);
}

float sunlight(float3 origin, float3 direction, float reach)
{
    return with_bodies() ? bodies_sunlight(origin, direction, reach) : grid_sunlight(origin, direction, reach);
}

// The unit direction the surface faces at `p`, from four samples at the corners of a
// tetrahedron.
float3 normal_at(float3 p, float h)
{
    pixel_floor = 0.0;
    // The four corners of a tetrahedron, sampled in a loop so the field is copied in once.
    float4 v;
    [unroll] for (int k = 0; k < 4; k++)
    {
        float3 corner = k == 0 ? float3(1, -1, -1) : k == 1 ? float3(-1, -1, 1) : k == 2 ? float3(-1, 1, -1) : float3(1, 1, 1);
        v[k] = field_at(p + corner * h);
    }
    float a = v.x;
    float b = v.y;
    float c = v.z;
    float d = v.w;
    float3 n = float3(a - b - c + d, -a - b + c + d, -a + b - c + d);
    float len = length(n);
    return len > 0.0 ? n / len : float3(0.0, 1.0, 0.0);
}

// How open `p` is to the sky along the normal `n`, from 0 to 1.
float openness(float3 p, float3 n, float reach)
{
    float shut = 0.0;
    float weight = 1.0;
    [loop] for (int i = 1; i <= 5; i++)
    {
        float h = reach * i / 5.0;
        // Only what is nearer than h shuts the point off at h.
        pixel_floor = h;
        shut += weight * max(h - field_at(p + n * h), 0.0) / reach;
        weight *= 0.6;
    }
    return saturate(1.0 - shut * 1.4);
}

// ---- Parts --------------------------------------------------------------------------------------

// The look of the surface at a point: its parts' colors and looks mixed by their weights, and the
// heaviest part.
struct Look
{
    float3 color;
    float4 look;
    int part;
    float weight;
    float3 at;      // the point in the space the heaviest part was made in, for its pattern
};

// The point `p` in the space the part of the basic solid `s` was named in, where its pattern is
// laid: the step's frame, three rows of the size of a Part, after the parts in `parts`.
float3 part_point(Step s, float3 p)
{
    Part f = parts[mode_info.w + (uint)s.extra.w];
    return float3(dot(f.color.xyz, p) + f.color.w, dot(f.look.xyz, p) + f.look.w, dot(f.pattern.xyz, p) + f.pattern.w);
}

Look look_of(uint part_plus_one)
{
    Look l;
    if (part_plus_one == 0)
    {
        l.color = float3(0.6, 0.6, 0.6);
        l.look = float4(0.6, 0.0, 0.0, 0.0);
        l.part = -1;
    }
    else
    {
        Part p = parts[part_plus_one - 1];
        l.color = p.color.rgb;
        l.look = p.look;
        l.part = (int)part_plus_one - 1;
    }
    l.weight = 1.0;
    l.at = float3(0.0, 0.0, 0.0);
    return l;
}

Look mixed(Look a, Look b, float share)
{
    if (share <= 0.0) return a;
    if (share >= 1.0) return b;
    Look m;
    m.color = lerp(a.color, b.color, share);
    m.look = lerp(a.look, b.look, share);
    float wa = a.weight * (1.0 - share);
    float wb = b.weight * share;
    m.part = wa >= wb ? a.part : b.part;
    m.at = wa >= wb ? a.at : b.at;
    m.weight = max(wa, wb);
    return m;
}

// The look the steps `first` to `first + count`, which hold no scatter, give the surface at `p`.
Look base_steps_look(uint first, uint count, float3 p)
{
    float values[StackRoom];
    Look looks[StackRoom];
    int top = 0;
    [loop] for (uint i = first; i < first + count; i++)
    {
        Step s = steps[i];
        if (s.info.z == 0)
        {
            values[top] = base_leaf_distance(s, p);
            looks[top] = look_of(s.info.y);
            looks[top].at = part_point(s, p);
            top++;
        }
        else if (s.info.z == 1)
            values[top - 1] = combine(s, values[top - 1], 0.0);
        else
        {
            top--;
            float a = values[top - 1];
            float c = values[top];
            values[top - 1] = combine(s, a, c);
            uint kind = s.info.x;
            float k = s.extra.y;
            float share = kind == Subtract ? blend_share(a, -c, k) : blend_share(a, c, k);
            if (kind == Union) looks[top - 1] = mixed(looks[top - 1], looks[top], a < c ? share : 1.0 - share);
            else if (kind == Intersect) looks[top - 1] = mixed(looks[top - 1], looks[top], a > c ? share : 1.0 - share);
            else if (kind == Subtract && looks[top].part >= 0)
                looks[top - 1] = mixed(looks[top - 1], looks[top], a > -c ? share : 1.0 - share);
        }
    }
    return looks[0];
}

// The look of a scatter's copy at `p`: its own solid's parts there, in its own space for patterns.
Look scatter_look(Step s, float3 p)
{
    float3 q = float3(dot(s.r0.xyz, p) + s.r0.w, dot(s.r1.xyz, p) + s.r1.w, dot(s.r2.xyz, p) + s.r2.w);
    ScatterInfo info = scatters[s.info.w];
    Place place = scatter_place(info, q);
    bool crossed;
    uint first;
    uint count;
    proto_cell(info.first.x + place.variant, place.local, crossed, first, count);
    if (!crossed) return look_of(s.info.y);
    Look l = base_steps_look(first, count, place.local);
    if (l.part < 0) return look_of(s.info.y);
    return l;
}

// The look the steps `first` to `first + count` give the surface at `p`, as lib/sculpt's Field.mix
// weighs the parts.
Look steps_look(uint first, uint count, float3 p)
{
    float values[StackRoom];
    Look looks[StackRoom];
    int top = 0;
    [loop] for (uint i = first; i < first + count; i++)
    {
        Step s = steps[i];
        if (s.info.z == 0)
        {
            values[top] = leaf_distance(s, p);
            if (s.info.x == ScatterKind) looks[top] = scatter_look(s, p);
            else
            {
                looks[top] = look_of(s.info.y);
                looks[top].at = part_point(s, p);
            }
            top++;
        }
        else if (s.info.z == 1)
            values[top - 1] = combine(s, values[top - 1], 0.0);
        else
        {
            top--;
            float a = values[top - 1];
            float c = values[top];
            values[top - 1] = combine(s, a, c);
            uint kind = s.info.x;
            float k = s.extra.y;
            if (kind == Union)
            {
                float share = blend_share(a, c, k);
                looks[top - 1] = mixed(looks[top - 1], looks[top], a < c ? share : 1.0 - share);
            }
            else if (kind == Intersect)
            {
                float share = blend_share(a, c, k);
                looks[top - 1] = mixed(looks[top - 1], looks[top], a > c ? share : 1.0 - share);
            }
            else if (kind == Subtract && looks[top].part >= 0)
            {
                float share = blend_share(a, -c, k);
                looks[top - 1] = mixed(looks[top - 1], looks[top], a > -c ? share : 1.0 - share);
            }
        }
    }
    return looks[0];
}

// The look of the surface at `p`.
Look surface_look(float3 p)
{
    Look none = look_of(0);
    if (with_bodies())
    {
        float joined = 1e10;
        Look look = none;
        bool any = false;
        [loop] for (uint i = 0; i < mode_info.y; i++)
        {
            Body b = bodies[i];
            if (b.info.y == 0) continue;
            float3 q = float3(dot(b.r0.xyz, p) + b.r0.w, dot(b.r1.xyz, p) + b.r1.w, dot(b.r2.xyz, p) + b.r2.w);
            float bound = (length(q - b.sphere.xyz) - b.sphere.w) * b.extra.x;
            if (any && bound >= joined + b.extra.y) continue;
            bool crossed;
            uint first;
            uint count;
            float v = proto_cell(b.info.x, q, crossed, first, count) * b.extra.x;
            Look l = look_of(0);
            if (crossed)
            {
                v = run_base_steps(first, count, q) * b.extra.x;
                l = base_steps_look(first, count, q);
            }
            if (!any) look = l;
            else
            {
                float share = blend_share(joined, v, b.extra.y);
                look = mixed(look, l, joined < v ? share : 1.0 - share);
            }
            joined = any ? smooth_min(joined, v, b.extra.y) : v;
            any = true;
        }
        return look;
    }
    if (!in_grid(p)) return none;
    float3 low;
    float size;
    uint2 b = cell_of(p - grid.xyz, low, size);
    if (b.y == Inside || b.y == 0) return none;
    return steps_look(b.x, b.y, p);
}

// ---- Patterns -----------------------------------------------------------------------------------

// The hash of the cell at whole coordinates `c`. lib/sculpt/pattern.snail computes the same, so a
// sheet shows a pattern's spots and speckles where the workshop does.
uint hash_bits(float3 c)
{
    int3 i = (int3)c;
    uint h = mix_bits(0x9e3779b9u * (uint)i.x + 1u);
    h = mix_bits(h + 0x85ebca6bu * (uint)i.y);
    return mix_bits(h + 0xc2b2ae35u * (uint)i.z);
}

// Three numbers from 0 up to but not including 1 for the cell at `c`.
float3 hash3(float3 c)
{
    uint h = hash_bits(c);
    return float3(unit_of(mix_bits(h + 1u)), unit_of(mix_bits(h + 2u)), unit_of(mix_bits(h + 3u)));
}

// The first of hash3's numbers alone.
float hash1(float3 c)
{
    return unit_of(mix_bits(hash_bits(c) + 1u));
}

float value_noise(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    float3 u = f * f * (3.0 - 2.0 * f);
    float n000 = hash1(i);
    float n100 = hash1(i + float3(1, 0, 0));
    float n010 = hash1(i + float3(0, 1, 0));
    float n110 = hash1(i + float3(1, 1, 0));
    float n001 = hash1(i + float3(0, 0, 1));
    float n101 = hash1(i + float3(1, 0, 1));
    float n011 = hash1(i + float3(0, 1, 1));
    float n111 = hash1(i + float3(1, 1, 1));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
        lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}

// How much of a part's pattern color shows at `at`: 0 to 1. Kinds: 1 stripes, 2 spots, 3 checks,
// 4 speckles (sculpt/look's Pattern).
float pattern_amount(uint kind, float3 at, float size)
{
    float3 x = at / size;
    if (kind == 1)
    {
        float band = abs(frac(x.y * 0.5) - 0.5) * 2.0;
        return smoothstep(0.46, 0.54, band);
    }
    if (kind == 2)
    {
        float3 cell = floor(x);
        float nearest = 10.0;
        [loop] for (int k = 0; k < 27; k++)
        {
            float3 at_cell = cell + float3(k % 3 - 1, (k / 3) % 3 - 1, k / 9 - 1);
            float3 middle = at_cell + 0.15 + hash3(at_cell) * 0.7;
            nearest = min(nearest, length(x - middle));
        }
        return 1.0 - smoothstep(0.3, 0.36, nearest);
    }
    if (kind == 3)
    {
        float3 cell = floor(x);
        return fmod(abs(cell.x + cell.y + cell.z), 2.0);
    }
    if (kind == 4)
    {
        float n = value_noise(x * 2.0) * 0.55 + value_noise(x * 4.1) * 0.3 + value_noise(x * 8.3) * 0.15;
        return saturate((n - 0.35) * 1.6);
    }
    return 0.0;
}

// The color of the surface: its parts' colors mixed, with the heaviest part's pattern over them.
float3 patterned(Look l)
{
    if (l.part < 0) return l.color;
    Part p = parts[l.part];
    uint kind = (uint)p.look.w;
    if (kind == 0) return l.color;
    return lerp(l.color, p.pattern.rgb, pattern_amount(kind, l.at, p.pattern.w));
}

// ---- Light --------------------------------------------------------------------------------------

float3 sky_color(float3 direction)
{
    float rise = saturate(direction.y * 0.5 + 0.5);
    return lerp(float3(0.80, 0.82, 0.86), float3(0.55, 0.64, 0.80), rise * rise);
}

// The light leaving a surface of `color` and `look` at `p`, facing `n`, seen along `view`.
float3 shade(float3 p, float3 n, float3 view, float3 color, float4 look, float reach)
{
    float3 to_sun = normalize(sun.xyz);
    float facing = dot(n, to_sun);
    bool quick = grid_info.w != 0;
    float lit = facing > 0.0 && !quick ? sunlight(p + n * grid.w * 0.01, to_sun, reach) : 1.0;
    float open = quick ? 0.8 : openness(p, n, grid.w * 0.6);
    float roughness = clamp(look.x, 0.05, 1.0);
    float metal = look.y;
    float3 diffuse = color * (1.0 - metal);
    float3 sky = lerp(float3(0.30, 0.28, 0.26), float3(0.55, 0.60, 0.70), n.y * 0.5 + 0.5);
    float3 halfway = normalize(to_sun - view);
    float power = 2.0 / (roughness * roughness * roughness * roughness + 1e-4);
    float3 spec_color = lerp(float3(0.04, 0.04, 0.04), color, metal);
    float spec = pow(saturate(dot(n, halfway)), power) * (power + 8.0) / 25.0;
    float3 sunny = float3(1.25, 1.18, 1.05) * max(facing, 0.0) * lit;
    float3 light = diffuse * (sunny + sky * open) + spec_color * spec * sunny * (1.0 - roughness * 0.7);
    // What the surface mirrors: the sky above and the floor below, blurred as it is rough, more of
    // it at a glancing angle (Schlick's Fresnel), and all of a metal's light.
    float3 mirrored = reflect(view, n);
    float3 around = lerp(lerp(float3(0.36, 0.35, 0.33), sky_color(mirrored), saturate(mirrored.y * 2.0 + 0.5)),
        sky * 0.9, roughness);
    float glancing = pow(1.0 - saturate(dot(n, -view)), 5.0);
    float3 sheen = spec_color + (1.0 - spec_color) * glancing * (1.0 - roughness);
    light += around * sheen * open * (1.0 - roughness * 0.5);
    light += color * look.z;
    // A thin rim where the surface turns away keeps a silhouette readable against the floor.
    float rim = pow(1.0 - saturate(dot(n, -view)), 4.0);
    return light + rim * 0.12 * open;
}

// The light leaving a surface in the toon style: the sun's light in three flat bands, a hard
// highlight on a shiny part, and the parts' own glow.
float3 toon_shade(float3 p, float3 n, float3 view, float3 color, float4 look, float reach)
{
    float3 to_sun = normalize(sun.xyz);
    float facing = dot(n, to_sun);
    bool quick = grid_info.w != 0;
    float lit = facing > 0.0 && !quick ? sunlight(p + n * grid.w * 0.01, to_sun, reach) : 1.0;
    float amount = max(facing, 0.0) * step(0.5, lit);
    float band = amount > 0.55 ? 1.0 : amount > 0.12 ? 0.62 : 0.3;
    float3 light = color * (0.38 + band * 0.9);
    float3 halfway = normalize(to_sun - view);
    if (look.x < 0.45 && pow(saturate(dot(n, halfway)), 2.0 / (look.x * look.x + 0.01)) > 0.5 && lit > 0.5)
        light += 0.6;
    return light + color * look.z;
}

float3 tonemapped(float3 x)
{
    x = saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
    return select(x <= 0.0031308, x * 12.92, 1.055 * pow(x, 1.0 / 2.4) - 0.055);
}

// A ball hit by the ray, or -1.
float ball_hit(float3 origin, float3 direction, float4 ball)
{
    float3 to = origin - ball.xyz;
    float b = dot(to, direction);
    float c = dot(to, to) - ball.w * ball.w;
    float h = b * b - c;
    if (h < 0.0) return -1.0;
    float t = -b - sqrt(h);
    return t > 0.0 ? t : -1.0;
}

float4 field_ps(FullscreenOut input) : SV_Target0
{
    float2 at = input.uv * 2.0 - 1.0;
    float reach_up = eye.w;
    float3 origin;
    float3 direction;
    float spread;
    if (up.w > 0.0)
    {
        origin = eye.xyz + right.xyz * (at.x * up.w * 0.5 * forward.w) - up.xyz * (at.y * up.w * 0.5);
        direction = forward.xyz;
        spread = 0.0;
    }
    else
    {
        origin = eye.xyz;
        direction = normalize(forward.xyz + right.xyz * (at.x * reach_up * forward.w) - up.xyz * (at.y * reach_up));
        spread = reach_up / right.w;
    }
    float far = 1e30;
    float3 color = sky_color(direction);
    float reach = grid.w * grid_info.x * 2.0;

    Graze graze;
    graze.near = false;
    graze.edge = false;
    float hit = grid_info.y != 0 ? march(origin, direction, 1e30, spread, graze) : -1.0;
    uint style = grid_info.z;
    if (hit >= 0.0) far = hit;

    // The floor, with rulers every `spacing` and a darker one every tenth.
    float floor_hit = -1.0;
    if (floor_at.w > 0.0 && abs(direction.y) > 1e-6)
    {
        float t = (floor_at.x - origin.y) / direction.y;
        if (t > 0.0 && t < far) floor_hit = t;
    }

    // Markers in front of everything else.
    int marker = -1;
    float marker_t = far;
    [unroll] for (int m = 0; m < 8; m++)
    {
        if (markers[m].w <= 0.0) continue;
        float t = ball_hit(origin, direction, markers[m]);
        if (t > 0.0 && (t < marker_t || (marker < 0 && floor_hit >= 0.0 && t < floor_hit)))
        {
            marker_t = t;
            marker = m;
        }
    }

    float3 view = direction;
    if (marker >= 0 && marker_t <= far && (floor_hit < 0.0 || marker_t < floor_hit))
    {
        float3 p = origin + direction * marker_t;
        float3 n = normalize(p - markers[marker].xyz);
        float light = 0.45 + 0.55 * saturate(dot(n, normalize(sun.xyz)));
        color = marker_colors[marker].rgb * light;
    }
    else if (hit >= 0.0 && (floor_hit < 0.0 || hit <= floor_hit))
    {
        float3 p = origin + direction * hit;
        float h = max(spread * hit, grid.w * 0.002) * 0.5;
        float3 n = normal_at(p, h);
        Look l = surface_look(p);
        if (style == 1)
            color = l.color;
        else if (style == 2)
            color = toon_shade(p, n, view, patterned(l), l.look, reach);
        else if (style == 3)
            color = shade(p, n, view, float3(0.62, 0.58, 0.53), float4(0.85, 0.0, 0.0, 0.0), reach);
        else
            color = shade(p, n, view, patterned(l), l.look, reach);
    }
    else if (floor_hit >= 0.0)
    {
        float3 p = origin + direction * floor_hit;
        float spacing = floor_at.y;
        float2 cell = p.xz / spacing;
        // A pixel's width on the floor, wider where the floor is seen at a slant.
        float pixel = (up.w > 0.0 ? up.w / right.w : spread * floor_hit) / max(abs(direction.y), 0.05);
        float2 width = pixel / spacing * 1.2;
        float2 lines = 1.0 - saturate(abs(frac(cell - 0.5) - 0.5) / max(width, 1e-5));
        float2 tens = 1.0 - saturate(abs(frac(cell / 10.0 - 0.5) - 0.5) * 10.0 / max(width, 1e-5));
        float ruler = max(max(lines.x, lines.y) * 0.35, max(tens.x, tens.y) * 0.7);
        float3 base = lerp(float3(0.78, 0.78, 0.76), float3(0.52, 0.53, 0.55), ruler);
        float3 to_sun = normalize(sun.xyz);
        bool quick = grid_info.w != 0;
        float lit = grid_info.y != 0 && !quick ? sunlight(p + float3(0.0, grid.w * 0.01, 0.0), to_sun, reach) : 1.0;
        float open = grid_info.y != 0 && !quick ? openness(p, float3(0.0, 1.0, 0.0), grid.w * 1.5) : 1.0;
        float3 light = base * (float3(0.95, 0.9, 0.82) * to_sun.y * lit + float3(0.42, 0.45, 0.5) * open);
        // The floor fades into the sky far away.
        float fade = saturate(floor_hit / floor_at.z);
        color = lerp(light, sky_color(direction), fade * fade);
    }
    // Ink where the ray grazed an edge of the model and went on, in the toon style.
    if (style == 2 && graze.edge && (marker < 0 || marker_t > far)) return float4(0.07, 0.07, 0.09, 1.0);
    return float4(tonemapped(color), 1.0);
}
