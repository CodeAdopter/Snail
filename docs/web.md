# Web apps, services and servers

Three libraries come with `snailc` for programs that run until they are stopped:

- `lib/web` serves HTTP/1.1: routes to handlers, JSON in and out, files carried inside the program,
  and the server under them, which reads requests strictly with Kestrel's limits.
- `lib/app` is the host under every such program, as ASP.NET's Generic Host is: settings from
  flags, environment variables and `app.toml`, logging, background tasks, a clean stop on Ctrl+C
  or SIGTERM, and a supervisor that starts a crashed program again.
- `lib/net` is TCP: the completion port (I/O completion ports on Windows, epoll on Linux) that the
  HTTP server runs on, a server for other protocols, and client connections.

They run on Windows and Linux. Snail Cloud, an API over a 65 GB chess database, is built on them.

## A web app in a minute

```
snailc init --web mysite
cd mysite
snailc run
```

Then open http://127.0.0.1:8080. `snailc init --web` writes a `snail.toml` that mounts the library
(`libs = ["web"]`), an `app.toml` of settings, a `public/` folder with a page, a style sheet and a
script, and a `main.snail` like this one:

```snail
use web

struct Site
    visits: int

struct Greeting
    text: str
    visits: int

fn setup(site: *Site, cfg: *Config) -> bool
    return true

fn hello(c: *Ctx[Site])
    let visits = atomic_add(&c.app.visits, 1) + 1
    c.json(Greeting(text: "Hello from mysite!", visits: visits))

fn main()
    var app = web_app[Site](setup)
    app.get("/api/hello", hello)
    app.files("/", embed_dir("public"))
    app.run()
```

- `Site` is what the app keeps for all its requests: its services, such as a database, a cache or
  counters. `web_app[Site](setup)` makes the app, and `run` calls `setup` once, after reading the
  settings, to fill them in. A `setup` that gives false stops the program.
- Each route gives a handler a `Ctx[Site]`: the request, the answer it fills in, and the services
  as `c.app`.
- `embed_dir("public")` carries every file under `public/` inside the program, so the program is
  one file to copy to a server.
- `run` serves until Ctrl+C or SIGTERM, then lets the requests in flight finish and returns.

`snailc init --api` starts a JSON API instead (a todo list you can add to with `curl`),
`snailc init --service` a program that works in the background, and `snailc init --net` a TCP
server.

## Routes

```snail
app.get("/items", list_items)
app.get("/items/:id", get_item)
app.post("/items", add_item)
app.put("/items/:id", change_item)
app.delete("/items/:id", remove_item)
app.patch("/items/:id", fix_item)
app.route("OPTIONS", "/items", item_options)
app.get("/files/*path", get_file)
```

- `:name` takes one segment of the path, and `*name` the rest of it, possibly empty. Read them with
  `c.param("id")`, or `c.param_int("id")` for a whole number.
- Routes match ignoring case, and with or without one trailing slash. They are tried in the order
  they were added.
- A path that matches only with other methods is answered 405 with an `Allow` header naming them.
  `HEAD` runs the `GET` route and sends no body. A `GET` that no route takes is looked for in the
  files, and anything else is answered 404.
- Handlers run on the server's worker threads, one per core, several at once. What they change in
  the services needs atomics (`atomic_add`) or a lock (`lock(&x.lock)` ... `unlock(&x.lock)`).
- A handler is a function's name or a lambda that uses only its parameters, since the app keeps it.

## What a handler is given

| `c.` | |
|---|---|
| `req`, `res`, `app` | the request (`WebRequest`), the answer (`WebResponse`) and the services |
| `param(name)` | a route's `:name` or `*name`, or `""` |
| `param_int(name)` | the same as a whole number, or none after answering 400 |
| `query(name)` | the query's decoded value, joined by commas when it repeats, or none when absent |
| `header(name)` | the first request header of that name, or `""`; names ignore case |
| `body[T]()` | the body read as JSON into a `T`, or none after answering 400 with what was wrong |
| `json(x)` | answers `x` as JSON: a struct, a list, an array, numbers, text, optionals |
| `text(s)`, `html(s)` | answers text, or a page |
| `status(code)` | sets the status; 200 until it is set |
| `error(code, message)` | answers `code` with `{"error": message}` |
| `redirect(url)` | 302 to `url`; `redirect(url, permanent: true)` gives 301 |
| `set_header(name, value)` | adds a header to the answer |
| `hold(s)` | a copy of `s` that lasts until the answer is sent |

The methods that may answer 400 give an optional, so `or return` leaves the handler once the
answer is made:

```snail
fn add_item(c: *Ctx[Shop])
    let item = c.body[Item]() or return
    let id = c.param_int("id") or return
    ...
```

Text in the request, the body's strings included, lasts until the handler returns. Keep a copy of
what the services hold on to: `own_text(s)` copies it into memory of its own.

## Files

`app.files(prefix, files)` serves files under `prefix`. `embed_dir("public")` gives every file under
the folder, paths with `/` and names starting with `.` left out, as a `[]EmbeddedFile`, each a
`path` and its `data`. They are served as ASP.NET's static files are:

- `ETag`, `Last-Modified` and `Accept-Ranges` on every answer; 304 for `If-None-Match` or
  `If-Modified-Since`; 412 for a failed `If-Match` or `If-Unmodified-Since`.
- One byte range is answered 206, a range past the end 416, and several ranges with the whole file.
- A path ending in `/` serves its `index.html`, and a path without an extension its `.html` file, so
  `/about` serves `about.html`.
- The `Content-Type` comes from the extension. `Cache-Control` is `app.cache_control`, `no-cache`
  until it is changed: browsers ask again each time and get a 304 while the file is the same.

No request reaches anything on the disk, as every file is in memory.

## Security

Every answer carries headers that make a browser refuse what the app did not mean to allow: a
content security policy allowing only the app's own scripts, styles, pictures and fonts (so no
script written inside a page), no framing, no MIME sniffing, no referrer, and no camera,
microphone or location. Change `app.headers` before `run` to loosen or add to them.

The server reads requests with Kestrel's limits and is stricter where a lenient parser is a known
risk: request smuggling (a body length given twice or both ways), header injection, oversized
heads and bodies, slow clients that hold connections open, and a body sent to a server that will
not read it. The parser is fuzzed (`snailc fuzz lib/web`). `WebLimiter` limits requests per key,
such as per address or per account, in memory of a fixed size.

There is no TLS yet. Put the app behind a server that has it, such as Caddy
(`reverse_proxy 127.0.0.1:8080`), which also gets and renews its certificates.

## Settings

`run` reads the settings before calling `setup`, and `setup` is given them as `cfg`. Each value is
looked for in this order:

1. a flag: `--port 9000` or `--port=9000`; a bare `--flag` is true;
2. an environment variable, the program's name and the key in capitals, with `_` for `.` and `-`:
   `MYSITE_PORT=9000`;
3. `app.toml` beside the program, or in the folder it runs in: `port = 9000`, `[db] path = "x"` for
   `db.path`;
4. the default the program gives.

```snail
fn setup(s: *Shop, cfg: *Config) -> bool
    s.db_path = own_text(cfg.text("db.path", "shop.db"))
    s.max_items = cfg.int("max-items", 1000)
    s.verbose = cfg.boolean("verbose", false)
    let all = cfg.read[ShopSettings]() or return false     # the whole file, as base/config reads it
    return true
```

`--config FILE` reads another TOML file. The host and the server read these keys:

| Key | Default | |
|---|---|---|
| `port` | 8080 | the port to listen on |
| `address` | `127.0.0.1` | `0.0.0.0` serves other machines too |
| `threads` | one per core | the server's worker threads |
| `max-connections` | 10000 | connections open at once |
| `max-body` | 1048576 | the largest request body, in bytes |
| `shutdown-ms` | 5000 | how long requests in flight may take to finish after a stop |
| `log` | `info` | the least level logged: `debug`, `info`, `warn`, `error` or `off` |
| `log-file` | | a file to log to, rather than standard error |
| `log-json` | false | log lines as JSON objects, as log collectors read them |
| `supervise` | false | start the program again whenever it crashes |

## Logging

`log_debug`, `log_info`, `log_warn` and `log_error` (from `base/log`) write a line with the time,
the level and the caller's file and line. A line below the level costs one test: its message is
not even made. At `log = "debug"` the app logs every request with its status.

## Background tasks

```snail
app.every(60000, |s| s.cache.trim())      # every minute, on a thread of its own
app.background(watch_queue)               # once, on a thread of its own, until the stop
```

A task is given the services. One started with `background` runs until it returns, and should
return once `stopping()` is true; `request_stop()` stops the program as Ctrl+C does. After a stop
`run` waits for the tasks to return.

## Stopping and the supervisor

On Ctrl+C, SIGTERM or `request_stop()`, `run` stops accepting connections, closes those waiting for
a request, gives the requests in flight up to `shutdown-ms` to finish (each connection closes after
its answer), waits for the tasks, frees the memory the connections used, and returns.

A program that hosts itself, or a test, calls `app.start()` and later `app.stop()`, which does the
same. `app.free_all()` then frees the routes, the files and the tasks the app was given, so a test
that starts an app ends with nothing left allocated.

With `supervise = true` the program runs itself again as a child, and starts the child once more
whenever it ends other than cleanly, waiting longer the faster it keeps failing (from a quarter of
a second to 30 seconds). A crash costs only the requests in flight. A stop reaches the child too,
and the supervisor ends with the child's exit code. It is off by default, as a debugger,
`snailc run --hot`, and a service manager such as systemd want the program itself.

## Services without HTTP

`service_app` is the same host without a server:

```snail
use app

struct Worker
    runs: int

fn setup(w: *Worker, cfg: *Config) -> bool
    return true

fn tick(w: *Worker)
    w.runs += 1
    log_info("tick {w.runs}")

fn main()
    var app = service_app[Worker](setup)
    app.every(1000, tick)
    app.run()
```

## TCP servers

`lib/net`'s `TcpServer` serves other protocols on the same completion port. Its handler is given
what a connection has received and not used yet; it answers with `c.send`, says how many bytes it
used, and may `c.close()` the connection after its answer. A handler that needs more bytes returns
0 and is called again when they arrive.

```snail
use net
use app

fn echo(c: *TcpConn, data: []u8) -> i64
    c.send(str(data))
    return data.len

fn main()
    var host: Host
    if not host.start(program_args()): exit(1)
    var server = TcpServer(port: host.config.int("port", 9000) as int, handler: echo)
    if not server.start()
        log_error(str(server.error))
        exit(1)
    host.wait()
    server.stop()
```

`opened` and `closed` are called as each connection opens and closes, and `c.data` holds the
program's own state for it. A connection whose unused bytes reach `max_input` is closed, and so is
one that sends and receives nothing for `idle_ms`.

`net_connect(host, port)` opens a connection to another server, waiting: `send`, `recv`,
`read_all`, `timeout(ms)`, `finish_sending` and `close`.

## Under the apps

`web_app` is built on parts a program can use directly, as Snail Cloud does to route its API by
hand:

- `WebServer`: the HTTP server. Give it `handler: fn(*WebRequest, *WebResponse)`, which every
  request reaches, and `app`, which handlers find as `req.app`. `start`, `drain(ms)` and `stop`.
  `stop` and `drain` close every connection, wait for the workers and free what `start` allocated;
  after a `start` that fails, only `error` is left to free.
- `WebFiles`: files served from memory, with the rules above. `add` copies the path and keeps the
  bytes as given, and `free_all()` frees the list.
- `WebLimiter`: a fixed-window rate limiter by key.
- `base/json`'s `JsonWriter` writes JSON as it goes, and `JsonDoc` reads JSON strictly, saying where
  it went wrong.
