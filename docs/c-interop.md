# Calling C

Snail calls C libraries through their headers. The generated C keeps every C name, and Snail
checks types on its side.

```snail
extern include "SDL3/SDL.h"                  # #included at the top of the generated C
extern type SDL_Window                        # a C type used only through pointers
extern type SDL_InitFlags = u32               # a C typedef of an integer
extern struct SDL_FColor                      # the fields Snail may use; the header defines the layout
    r: f32
    g: f32
    b: f32
    a: f32
extern union SDL_Event                        # declared like a struct
    type: u32
    key: SDL_KeyboardEvent
extern enum SDL_GPULoadOp                     # members keep their C names
    SDL_GPU_LOADOP_LOAD = 0
    SDL_GPU_LOADOP_CLEAR = 1
extern const SDL_INIT_VIDEO: SDL_InitFlags = 0x20
extern const SDL_PROP_WINDOW_CREATE_TITLE_STRING: cstr   # no value: referenced by name only
extern fn SDL_Init(flags: SDL_InitFlags) -> bool
```

Header search folders come from `include` in `snail.toml` or a library's `library.toml`; libraries
to link come from `link` and `libpath`.

## Declarations

- A value given to an `extern const` or enum member lets Snail fold it and `match` on it. The
  generated C checks every such value against the header with a `_Static_assert`, so a wrong
  binding fails to build.
- `sizeof` of a C type is C's own `sizeof`. Fields Snail is not told about still exist in C.
- `extern "puts" fn put_line(text: cstr) -> int` binds a C function under another Snail name.
  Without an `extern include`, the function must be declared by a header the runtime already
  includes (`stdio.h`, `stdlib.h`, `string.h`).
- If a binding's types do not match the header, `snailc check` reports clang's error at the Snail
  line of the call.

## Types at the boundary

- `cstr` is a C string (`const char *`). A string literal or string constant passes as one, as
  does a choice between them (`debug ? "on" : "off"`). `str(c)` converts a `cstr` to a `str`, and
  `print` accepts both. `*void` accepts any pointer.
- A pointer returned by a C function takes the type its binding declares, so a `char **` result
  may be bound as `**u8`.
- `extern fn(A, B) -> R` is a plain C function pointer. Unlike a Snail function value it
  captures no variables, so it may be stored anywhere: fields, arrays, globals. A pointer converts
  to one with `as`, `null` is the empty value, and it is called like a function. A Snail function
  (not a method, not one with compile-time parameters or `@nosave`) passes where one is expected,
  for C callbacks, including where a type named over one is expected, such as a callback bound as
  `extern type SDL_EventFilter = extern fn(*void, *SDL_Event) -> bool`: `SDL_AddEventWatch(on_event,
  null)`. COM interfaces such as Direct3D 12 are called through their vtables this way:
  `(com_slot(list, 53) as extern fn(*void, *void, u32, u32))(list, heap, 2, i)`.
- Keywords that never begin an expression or statement (`type`, `packed`, `init`, `use`,
  `static`, `extern`, `extend`, `struct`, `enum`) may name fields, methods, parameters and locals,
  so C structs with such field names bind directly: `event.type`. `match` and `loop` may name
  fields and methods reached through a dot.

## Generating bindings

```
snailc bind SDL3/SDL.h --prefix SDL_ -I vendor/include -o sdl3.snail
```

`snailc bind` writes these declarations for a whole C library from its headers. It reads types,
enums, structs and functions from clang's JSON syntax tree. Constants defined as macros are
compiled into a small C program that prints their values, so each value is the one the C compiler
computes. Declarations Snail cannot express, such as functions taking `...`, are skipped and
listed. A declaration's documentation comment (`/** ... */` or `///`) is written above it as Snail
comment lines, its `\param`s as a list and `\returns` as a sentence, so hover, completion and
parameter hints show the library's own documentation. A function pointer, as a callback typedef or
a struct field, becomes an `extern fn` type
when every part of it has a Snail type, and `*void` otherwise. A flag constant takes the typedef
its name starts with (`SDL_INIT_VIDEO` is an `SDL_InitFlags`) only when its value fits that type,
so a `-1` among unsigned flags stays an `int`. The header is read as clang sees it on the machine
running bind, so bindings written on Windows also declare Windows-only functions; such a
declaration costs nothing on another platform unless a program calls it.
