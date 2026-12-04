# Guides for AI agents

Each folder holds one guide as a Claude Code skill, a `SKILL.md` with front matter that says when
to use it:

| Skill | `snailc guide` | Teaches |
|---|---|---|
| `snail` | `snailc guide` | The language: one program with most of the syntax, the traps where a guess fails, the commands and the base library |
| `snail-game` | `snailc guide game` | 2D games with `lib/game` and `lib/math`, a whole game, and a pointer to `lib/engine` |
| `snail-hot` | `snailc guide hot` | `snailc run --hot` from an agent's side: running a session, reading its lines, what patches and what restarts |
| `snail-sculpt` | `snailc guide sculpt` | 3D models with `lib/sculpt`: a model with its report and sheet, the traps, the calls, and the live window |

They teach what differs from a guess rather than restating the reference in `docs/`: an agent
already knows what a loop is, and loses its time on the guesses that fail.

They ship inside `snailc`, which embeds these files (`compiler/src/driver/guides.snail`), so they
always match the compiler that prints them. `snailc guide` prints one without its front matter,
`snailc setup` writes them to `~/.claude/skills/<name>/SKILL.md` when Claude Code is present, and
`snailc init` writes an `AGENTS.md` that points other agents to `snailc guide`.

`tools/test` keeps them true (`tools/test/skills.snail`): every `snail` block is a whole program
that must build, a block followed by a `text` block must print exactly that text, and a block that
uses `lib/game` runs a few frames in its test mode. Inline code in tables is not checked, so keep
claims there to names that the blocks or the libraries show.

To see whether a change helps, give a fresh agent only the guides, ask it for a program, and count
the compile errors before its first clean build.
