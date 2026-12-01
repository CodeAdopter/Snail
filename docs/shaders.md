# Embedded files and shaders

## embed

`embed("font.bin")` bakes a file into the executable and returns its bytes as a `[]u8`. The path
is relative to the Snail file that names it, and the generated C includes the bytes with `#embed`.
A path whose first segment is a mounted library is resolved inside that library, as a `use` line
is: `embed("engine/ui/font.txt")`. The same rule applies to `shader` paths and to an HLSL
`#include` that is not found beside the including file.

## embed_dir

`embed_dir("public")` bakes every file under a folder into the executable and returns them as a
`[]EmbeddedFile`, a built-in struct of the file's `path` under the folder, with `/` between
folders (`css/site.css`), and its `data: []u8`. Files and folders whose names start with `.` are
left out, and the order is the folder listing's. The folder is found as `embed`'s path is. A web
app serves them with `app.files("/", embed_dir("public"))` ([web.md](web.md)), so it ships as one
file.

## shader

```snail
let sprite = shader("sprite.hlsl", vertex: "vs_main")
```

`shader(path, vertex: entry)` compiles an HLSL shader with DXC during the build (`fragment:` and
`compute:` select the other stages), so a shader error is a build error. It returns a built-in
`ShaderCode`:

| Field | Meaning |
|---|---|
| `dxil: []u8`, `entry: cstr`, `stage: u32` | the compiled code, its entry point, and the stage: 0 vertex, 1 fragment, 2 compute |
| `source: cstr`, `compiler: cstr` | full paths of the HLSL file and of the DXC that built it, for reloading while the program runs |
| `includes: cstr` | the program's library folders joined by `;`, passed to DXC as `-I` so library includes resolve |
| `samplers`, `storage_textures`, `storage_buffers`, `uniform_buffers` | the counts SDL GPU's shader creation needs |
| `rw_storage_textures`, `rw_storage_buffers`, `threads_x`, `threads_y`, `threads_z` | compute shaders only |

The counts come from DXC's own listing of the shader's resource bindings, so they always match the
compiled code. A resource in a register space where SDL binds nothing for that stage, such as a
fragment shader reading a constant buffer at `b0, space1`, is an error at the `shader` call.

Compiled shaders are cached, keyed by the shader's text, every HLSL file beside it and every file
it includes, the entry point, the stage and the DXC binary. `dxc = "..."` in `snail.toml` or a
library's `library.toml`, or `--dxc`, selects the DXC to run.

## Sharing layouts with HLSL

A struct or numeric constant marked `@hlsl("types.hlsli")` is written into that HLSL header (its
path relative to the Snail file) before any shader compiles, so a shader includes exactly the
layout the program fills:

```snail
@hlsl("../shaders/sky_types.hlsli")
struct SkyValues
    hour: Vec4
    sun_dir: Vec4
```

Each field is checked against HLSL cbuffer packing rules: a `Vec4` after a lone `f32`, or an array
of `f32` (HLSL pads each element to 16 bytes), is an error at the field rather than wrong data on
the GPU. Fields may be `f32`, `i32`, `u32`, `Vec2`, `Vec3`, `Vec4`, `Quat`, `Mat4` or structs marked
`@hlsl`.

Several Snail files may write into one header, each owning its own part, and a program that loads
only some of them leaves the other parts unchanged. A header is rewritten only when its content
changes, so it works with shaders reloaded while the program runs.
