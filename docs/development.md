# Development

The state of work on `main` that is not in a release yet. Released versions list their issues in
[known-issues.md](known-issues.md). Contributions are welcome; see
[CONTRIBUTING.md](../CONTRIBUTING.md).

## Known issues

### Language and compiler

- `new T` gives a zeroed `T`, not one with its fields' defaults. A struct with defaults made on the
  heap needs them assigned, as `*p = web_app[S](setup)` does for a `WebApp[S]`.
- A function that keeps a parameter of a function type (stores it in a field, global, list or
  `var`) cannot be a function value itself, since calls through the value could not be checked.
- `compiler/src` must build with the last release (0.1.7), so it cannot use what came after it.
  Neither can `lib/base`, which the compiler and `tools/` mount. Their `lo..hi + 1` ranges can
  move to `..=` now that 0.1.7 has it; the other libraries and the tests already use it.

### Libraries

- `base/mem`'s `keep` copies into one arena without a lock, so it must not be used from several
  threads at once. Servers copy request text with `own_text` instead.
- `WebServer` reads a whole request body into memory, up to `max-body` (1 MB unless set). There are
  no streamed uploads.
- On Windows the supervisor passes a stop on to its child only through the console (Ctrl+C). A
  supervisor stopped another way, by a service manager or `taskkill`, leaves the child running. On
  Linux it forwards SIGTERM.

### Tests

- `hot_replay/`, `hot_checkpoint/` and `hot_busy/` in `tools/test` depend on timing: the runner
  gives the hot suite the machine to itself, but other work on the machine can still fail them;
  run alone, they pass.

## Not done yet

- **TLS and ACME** (phase 4 of the plan). `lib/web` speaks plain HTTP; put HTTPS in front with a
  reverse proxy such as Caddy, which also gets and renews the certificates.
- **Snail Cloud on `lib/web`.** The port was made and measured on a copy (`/v1/eval` 247k to 256k
  req/s at p50 0.08 ms, as fast as the Snail Web build); the project itself still runs on Snail
  Web, whose HTTP chunk-size parser has the signed overflow that `lib/web` fixed. The numbers come
  from a store of 1 million positions, not the full 65 GB one.
- **Snail Cloud on Linux.** `lib/web` serves on Linux, but Snail Db's operating-system layer
  (`db_os.h`) and Snail Cloud's own (`cloud_os.h`) are Win32 only and need POSIX versions.
- **More of `lib/web`:** HTTP/2, WebSockets, compressed answers, serving a folder from the disk
  (only files carried in the program are served), cookies and sessions, and CORS. Routes are tried
  one by one in the order they were added, which suits tens of routes, not thousands.
- **From the plan:** the friction measure (small programs written cold by an agent from the skill,
  counting compile attempts) has been run for the distance-field `lib/sculpt` of 0.1.7: two failed
  builds in 24, both on a line wrapped after an operator, which the language now accepts. It has
  not been run for the mesh `lib/sculpt` or the language guide alone. `snailc fmt` and loops at compile
  time are not started; `snailc fix` waits for the next change that breaks code.
- **`lib/sculpt` makes triangles, not distance fields**, since 0.1.7: a model is made into meshes
  in milliseconds (a lighthouse of 17,000 triangles in 45 ms, where meshing its field took 37 s),
  cuts are mesh booleans, and anchors, checks, sheets and colliders ask the triangles. Blends,
  `Solid.packed`, `bodies(detail)` as GPU packs, `game/field_view`, the disk cache of meshes and
  the `detail` arguments are gone; `smooth`, `roughen`, `faceted`, `lowpoly` and
  `Sculpt.tolerance` are new, and `on` stands a solid in the anchor's frame, as `recess` cuts.
  What it lacks is listed in [sculpt.md](sculpt.md#not-yet).
