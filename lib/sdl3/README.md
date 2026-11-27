# sdl3

[SDL 3](https://libsdl.org) for Snail programs: windows, keyboard, mouse and gamepad input, audio,
the 2D renderer and the SDL GPU API. Mount it by name and use the bindings:

```toml
libs = ["sdl3"]
```

```snail
use sdl3/sdl

fn main()
    SDL_Init(SDL_INIT_VIDEO)
    let window = SDL_CreateWindow("hello", 640, 480, 0)
    let renderer = SDL_CreateRenderer(window, null)
    var running = true
    while running
        var e: SDL_Event
        while SDL_PollEvent(&e)
            if e.type == SDL_EVENT_QUIT as u32: running = false
        SDL_SetRenderDrawColor(renderer, 30, 30, 40, 255)
        SDL_RenderClear(renderer)
        SDL_RenderPresent(renderer)
    SDL_Quit()
```

The library brings the SDL headers, links SDL and copies the SDL library next to the program's
executable, so the program runs from its build folder with nothing installed. SDL is released
under the zlib license (`LICENSE.txt`), which allows shipping it with a program.

## Files

| Path | What it is |
|---|---|
| `sdl.snail` | The bindings, written by `snailc bind` (see below); do not edit by hand |
| `include/SDL3/` | The SDL 3.4.18 headers |
| `windows/SDL3.dll`, `windows/SDL3.lib` | SDL 3.4.18 for x86-64 Windows and its import library |
| `linux/libSDL3.so.0` | SDL 3.4.18 for x86-64 Linux |
| `LICENSE.txt` | SDL's license |

The headers and the Windows files are those of the official release,
`SDL3-devel-3.4.18-VC.zip` from https://github.com/libsdl-org/SDL/releases/tag/release-3.4.18
(SHA-256 `78d84602ae616cfe26b33a73b7d3b9b6b56e8a6650e53d92c9c6ca938f747acd`).

SDL publishes no Linux binaries, so `libSDL3.so.0` was built from the release's source,
`SDL3-3.4.18.tar.gz` (SHA-256 `9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3`),
on Ubuntu 24.04 with gcc, configured with

```
cmake -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF
      -DSDL_EXAMPLES=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_PIPEWIRE=OFF -DSDL_X11_XSCRNSAVER=OFF
```

and stripped with `strip --strip-unneeded`. It needs only libc and libm (glibc 2.38 or later) and
loads everything else when it starts: X11 and Wayland for video, PulseAudio (which PipeWire
systems also provide) and ALSA for audio, Vulkan and OpenGL for the GPU API and the renderer.

## Regenerating the bindings

From this folder:

```
snailc bind SDL3/SDL.h --prefix SDL_ --prefix SDLK_ -I include -o sdl.snail
```

Run on Windows, the bindings also declare SDL's Windows-only functions; a declaration a program
does not call costs nothing on Linux.
