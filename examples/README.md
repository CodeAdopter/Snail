# Snail examples

Programs to read, run and change. They start simple and get harder, and every one explains
itself in plain language, so you can learn Snail by reading them from top to bottom.

Run any of them from the repository root:

```
snailc run examples/easy/fizzbuzz.snail
snailc run examples/hard/text_adventure          # a folder: its snail.toml says where to start
snailc run examples/hard/text_adventure play     # ...and play it yourself
```

Each file begins with the problem, the idea behind the solution, and a **You'll see** list of the
Snail features it uses. Every example prints the same thing each time it runs, and that output
is kept next to it (`name.out`, or `expected.out` in a folder), so you can compare.

`snailc run` makes a debug build, which checks every array index for you. Add `-c release` for
full speed: `snailc run -c release examples/hard/regex.snail`.

## Easy

| Example | What it does | Snail you'll meet |
|---|---|---|
| [fizzbuzz](easy/fizzbuzz.snail) | The classic warm-up, solved two ways | `for` ranges, `if`/`elif`, `match` as a value, `assert` |
| [two_sum](easy/two_sum.snail) | Two snacks that cost exactly your coins | slices, returning two values, `while` |
| [palindromes](easy/palindromes.snail) | "Step on no pets!" reads the same backwards | text, bytes, character literals, `continue` |
| [balanced_brackets](easy/balanced_brackets.snail) | Are the brackets properly matched? | a list as a stack, `match` on characters, `defer` |
| [guess_the_number](easy/guess_the_number.snail) | Binary search: 1000 numbers in 10 guesses | `loop`, default and named arguments |
| [reverse_words](easy/reverse_words.snail) | "slow and steady" into "steady and slow" | slicing, lists of text, `ref` parameters |
| [roman_numerals](easy/roman_numerals.snail) | 2026 is MMXXVI, and back again | constant tables of tuples, building text |
| [run_length](easy/run_length.snail) | "WWWWBBB" squeezed into "4W3B" | `format` into a buffer, digits to numbers |
| [best_time_to_sell](easy/best_time_to_sell.snail) | Buy low, sell high, in one pass | three return values, `min`/`max` |
| [pascal_triangle](easy/pascal_triangle.snail) | Pascal's triangle, hiding a fractal | fixed-size arrays, printing in columns |

## Medium

| Example | What it does | Snail you'll meet |
|---|---|---|
| [word_count](medium/word_count.snail) | The most common words in a poem | a hand-made hash table, struct methods, sorting |
| [lru_backpack](medium/lru_backpack.snail) | A backpack that drops what you used least recently | arrays indexed by an enum, field defaults |
| [merge_naps](medium/merge_naps.snail) | Overlapping naps merged into blocks | lists of structs, struct update `..` |
| [snail_and_hare](medium/snail_and_hare.snail) | Linked lists, and catching a loop | `new`, pointers, `null`, recursion |
| [morning_routine](medium/morning_routine.snail) | Put tasks in an order that obeys every rule | `[Task]int`, `Task.count`, slices of tuples |
| [garden_path](medium/garden_path.snail) | The quickest way across a muddy garden | a priority queue, Dijkstra's method |
| [islands](medium/islands.snail) | Count and name the islands in a pond | 2D arrays, a queue, breadth-first search |
| [autocomplete](medium/autocomplete.snail) | Type "sn", get snack, snail, snore... | a trie stored in one list |
| [big_numbers](medium/big_numbers.snail) | 100! and 2^1000, digit by digit | growing lists, carrying |
| [game_of_life](medium/game_of_life.snail) | Blinkers, blocks and a glider | arrays copied by value, wrapping edges |
| [edit_distance](medium/edit_distance.snail) | How many edits turn snail into nails? | dynamic programming tables |

## Hard

| Example | What it does | Snail you'll meet |
|---|---|---|
| [sudoku](hard/sudoku.snail) | Solves a famously hard sudoku | `@bits` digit sets, backtracking |
| [n_queens](hard/n_queens.snail) | Counts queen placements on boards up to 12 x 12 | bit tricks, looping over set bits |
| [regex](hard/regex.snail) | A regular expression engine, and why a naive one blows up | 256-bit character sets, two algorithms checked against each other |
| [tiny_compiler](hard/tiny_compiler.snail) | A lexer, a parser and a stack machine for a calculator language | enums, recursive methods, error messages with a `^` |
| [huffman](hard/huffman.snail) | Squeezes text to 43% of its size and back | trees in a list, packing bits into words |
| [maze](hard/maze.snail) | Makes a random maze, then solves it | a seeded random number generator, a stack |
| [text_adventure](hard/text_adventure/main.snail) | Find the golden lettuce | a program in several files, `snail.toml`, `init`, reading input |

## Snail features

| Example | What it shows |
|---|---|
| [enums_and_match](features/enums_and_match.snail) | Enum methods, chosen values, enum-indexed arrays, `match`, in a rock-paper-scissors tournament |
| [structs_and_operators](features/structs_and_operators.snail) | Operator functions, struct constants, field defaults, struct update, on a trampoline |
| [packed_types](features/packed_types.snail) | A date in 2 bytes and a card in 1, with signed and enum fields |
| [distinct_types](features/distinct_types.snail) | Number types with methods, `@display` and `@ordinal`, in a snail race |
| [bit_sets](features/bit_sets.snail) | `@bits` sets of salad toppings: union, intersection, difference |
| [compile_time](features/compile_time.snail) | Folded constants, compile-time parameters, `init` blocks, CRC-32 |
| [defer_and_with](features/defer_and_with.snail) | Clean-up that runs however a block ends |
| [lambdas](features/lambdas.snail) | Functions as values, lambdas that capture, tables of functions |
| [generics](features/generics.snail) | One `largest[T]` and one `Shelf[T]` for every type, and functions that return functions |
| [generators](features/generators.snail) | `yield`: endless Fibonacci numbers, a climbing snail, and chains of sequences |
| [queries](features/queries/main.snail) | A snail race leaderboard with `where`, `select`, `min_by` and `sorted_by` from `base/seq` |
| [unions](features/unions.snail) | Tagged unions, and the bits inside a float |
| [lists_and_slices](features/lists_and_slices.snail) | Arrays, lists and slices, and how copying differs between them |
| [functions](features/functions.snail) | Defaults, named arguments, `ref`, tuples, methods, `extend` |
| [strings_and_format](features/strings_and_format.snail) | A cafe receipt: format slots, slicing, parsing, UTF-8 |
| [simd](features/simd.snail) | Counting letters 32 at a time with vector types |
| [threads](features/threads.snail) | Counting primes on 8 threads with `spawn`, `join` and atomics |
| [c_interop](features/c_interop.snail) | Calling `qsort`, `strtol` and `toupper` from C |
| [gpu_kernel](features/gpu_kernel/main.snail) | A million Collatz chains in a `@kernel` on an NVIDIA GPU (or the CPU without one), then twice as fast with a bit trick |

## Games

Games open a window and use [`lib/game`](../docs/game.md); play them with the keyboard or a
gamepad. `snailc init --example <name>` copies one into a folder of your own, and an installed
`snailc` has them too, so this works without the repository.

| Example | What it does | Snail you'll meet |
|---|---|---|
| [survivors](games/survivors/main.snail) | Beetles crawl in from every side; your shell shoots by itself; level up and pick upgrades | `use game`, the game loop, a following camera, `for ref`, `swap_remove`, a `SpatialGrid` |

## Adding an example

- One program per file, or a folder with a `snail.toml` for a program in several files. Keep it
  self-contained: the examples use only the language and its built-ins, so a reader sees all of
  the code. (The GPU example also mounts `lib/cuda`.)
- The output must be the same on every run and every machine: no timings, addresses or random
  numbers without a fixed seed.
- Comments here are written for someone new to programming in Snail: plain words, short
  sentences, a little fun. This is on purpose, and differs from the terse style
  [CONTRIBUTING.md](../CONTRIBUTING.md) asks for in the compiler and libraries. Start the file
  with the problem, the idea, a **You'll see** list and a **Run it** line, like the others.
- Save the output next to it with LF line endings, as `name.out` (or `expected.out` in a
  folder). `snailc run tools/test` builds and runs every example and compares the output exactly.
- A game goes in `games/`, as a folder whose `snail.toml` mounts `game`. It prints nothing, so it
  has no output file: `tools/test` runs it for 600 frames without a screen and checks that it
  ends without an error.
