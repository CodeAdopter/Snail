---
name: snail-hot
description: Change a running Snail program without restarting it, with snailc run --hot (Windows). Use when building or tuning a Snail game live, when asked to open a hot window or keep a game running while editing it, or when a session prints Patched, Error, Note or Restarting lines. Tells what patches, what restarts, and how to read the session.
---

# Hot mode: changing a running program

`snailc run --hot` builds a debug build, starts it, and keeps it running while its code changes.
Each time a file it was built from is saved, the session compiles the program again and the
changed functions go into the running program at its next frame, usually 0.1 to 0.3 seconds after
the save. The window, the game's state and where the player was all stay. Windows only for now.
The language is in `snailc guide`, games in `snailc guide game`.

## Running a session as an agent

1. Start it in the background with its output going to a file, from the project folder:
   `snailc run --hot > hot.log 2>&1`. Program arguments go after `--`.
2. Wait for the `Hot` line, as in `until grep -q '  Hot  ' hot.log; do sleep 0.2; done`. An error
   after `Compiling` and no `Hot` line means the program did not build: fix it and start again.
3. Before each save, note the log's length (`wc -l < hot.log`); after it, read from that line on.
   The session's line for a save arrives 0.1 to 0.3 seconds after it, usually before you look.
4. Every write of a file is a save. A change made in several edits gets a result per edit, and a
   half-written one prints an Error, which is harmless. Write a whole change at once when you can.
5. The session ends when the program does, without a line of its own: when the window is closed,
   or when the program's process is stopped. The program runs as `main.exe` (named after the main
   file) in `%LOCALAPPDATA%\snailc\builds\main-hot-<hash>\`, and after a restart it is a new
   process. Stop it by its id: `Get-Process main | Select-Object Id, Path`, then
   `Stop-Process -Id <id>`.

| Line | Means |
|---|---|
| `Patched  main (main.snail:6), twice (main.snail:2)  92 ms` | The running program has the new code: these functions, and the time from the save |
| `<path>:12:5: error: ...`, then `Error  the program goes on with its last good code` | Fix the error and save again; nothing else changed |
| `Note  ...` | Part of the change waits for the next start; the note says which |
| `Restarting  <reason>`, then `Built  <name>  450 ms` | The change cannot be patched; the program was built again and started over, with fresh state |
| `Unchanged  the running program has this code already` | The save changed nothing that runs, such as a comment, or it undid an error |
| `Waiting  the program has not reached a hot point...` | The program is not in its frame loop: it is paused in a dialog, or it is not a game |

A `Patched` line also lists library functions used for the first time and functions whose lines
moved, and a long list ends in `and 7 more`, so your function may be among those. A new function
that nothing calls yet is not listed. Program output (`print`) goes to the same log, between the
session's lines, which start with a right-aligned word; give your own prints a prefix to find them.

## What a save can do without a restart

- Change any function's body, including `main`'s frame loop. `main` goes on at the same loop with
  its variables as they were.
- Add functions, structs, enums, globals and constants, and use library functions for the first
  time.
- Add a `var` or `let` to `main`, before its loop or inside it: its declaration runs once, when
  the new code arrives, even with a computed value such as `Timer.every(0.25)`.
- Change a `let`'s value in `main`: it is made again with the new value. A `var` keeps the value it
  has (a note says so), because it holds state.
- Change a number constant: every function that uses it is patched.

## What waits, and what restarts

- **Waits for the next start**, with a note: statements before `main`'s loop other than
  declarations (they ran already), a `var`'s new starting value, and a global's new starting
  value.
- **Restarts**, with the reason: a struct's fields or an enum's members changed, a function's
  parameters or result changed, a text, array or struct constant changed, a global that starts at a
  computed value changed or was added, or the C headers changed. Data in the old layout cannot
  meet code written for the new one, so the program starts over rather than crash.

## Writing code that stays hot

- Keep the frame loop in `main` (`while win.frame()` or `while app.frame()`), and put what you
  will tune inside the loop or in a `let`, not in code that runs once before it.
- Decide a struct's fields early, or expect a restart when they change; methods and new structs
  patch freely.
- A program with a loop of its own takes changes where it calls `hot_point()` once a pass.
  lib/game and lib/engine call it in their `frame()`. Elsewhere `hot_point()` does nothing.
- To get fresh state without restarting, give the game a reset key (`if win.pressed(R)`) that
  sets its variables again.

```snail
fn main()
    var turn = 0
    while turn < 1000
        hot_point()             # a running hot build takes saved changes here
        turn += 1
        if turn % 100 == 0: print("turn {turn}")
        sleep_ms(16)
```

## Starting from an empty window

```
snailc init --game sketch
cd sketch
snailc run --hot > hot.log 2>&1      # in the background
```

Then grow `main.snail` one save at a time: a square, keys that move it, a list of shots fired on
click, enemies on a timer. Each save shows up in the open window. Read `hot.log` after each one.
