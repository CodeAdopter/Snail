# Snail examples

Small, complete applications to start from. Each one runs as it is, and each is the shape of a
real program you can grow: copy the folder, rename it, and change it.

| Example | What it is | Run it |
|---|---|---|
| [hello.snail](hello.snail) | The smallest program, greeting the names it is given | `snailc run examples/hello.snail -- Ada` |
| [window](window/main.snail) | A game window and its loop: a square that the arrow keys move | `snailc run examples/window` |
| [web_app](web_app/main.snail) | A web app: pages carried inside the program, and a JSON route | `snailc run examples/web_app` |
| [web_api](web_api/main.snail) | A JSON API: a todo list to read, add to and finish over HTTP | `snailc run examples/web_api` |
| [text_adventure](text_adventure/main.snail) | A game played by typing, in several files | `snailc run examples/text_adventure play` |
| [games/survivors](games/survivors/main.snail) | A whole game: beetles crawl in from every side, your shell shoots by itself, and you level up | `snailc run examples/games/survivors` |

Run them from the repository root. The web examples serve http://127.0.0.1:8080 until you stop
them with Ctrl+C; their `app.toml` holds the port and the other settings. `snailc run` makes a
debug build, which checks every array index for you. Add `-c release` for full speed.

`snailc init` writes the same starting points into a folder of your own, with no repository
needed: `snailc init --game`, `--web` and `--api` start the window, the web app and the JSON API.
`snailc init --example survivors` copies the game.

## Learning the language

The step-by-step programs that teach Snail, from FizzBuzz to a regex engine, are the **Example
programs** topic of [Snoogle](https://github.com/CodeAdopter/Snoogle), the Snail question-and-answer
site, where each one is shown with its real output. They are also kept in
[tests/examples](../tests/examples), grouped as `easy`, `medium`, `hard` and `features`, where
`tools/test` runs every one against its saved output. [docs/language.md](../docs/language.md) is
the reference.

## Adding an example

- An example is an application someone would start from, not an exercise: one file, or a folder
  with a `snail.toml`. Keep its comments plain and friendly, written for someone new to Snail,
  and start it with what it is and a **Run it** line, like the others.
- `snailc run tools/test` runs every example. A program that prints the same thing on every run
  keeps that output beside it, as `name.out` or `expected.out` in its folder, and must print it
  exactly. A server, a folder with an `app.toml`, is only checked, since it runs until stopped. A
  game prints nothing and runs for 300 frames without a screen, and must end without an error.
- A game goes in `games/`, as a folder whose `snail.toml` mounts `game`. `snailc init --example`
  offers every game there, and an installed `snailc` carries them in `share/snail/examples`.
