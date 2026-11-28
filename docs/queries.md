# Queries

`base/seq` gives every array, slice, list, `str` and seq the query methods LINQ users know. It is
part of `lib/base`, which a project mounts by name:

```toml
libs = ["base"]
```

```snail
use base/seq

let names = enemies.where(|e| e.hp > 0).select(|e| e.name).to_list()
let hurt = enemies.count_where(|e| e.hp < e.max_hp)
let nearest = enemies.min_by(|e| e.pos.distance(player))
let line = enemies.where(|e| e.boss).select(|e| e.name).join(", ")

for (i, e) in enemies.where(|e| e.hp > 0).with_index()
    print("{i}: {e.name}")
```

The library is ordinary Snail: [lib/base/seq.snail](../lib/base/seq.snail) is a list of
`extend seq[T]` methods written with `yield` (see
[language.md](language.md#generators-and-sequences)), so a program can add its own the same way.
It is not yet stable; its methods may change between releases.

## What a query compiles to

Each method call is written out where it is used, so a chain becomes one loop in the function
that runs it, with the lambdas' bodies in place. `xs.where(|x| x % 3 == 0).select(|x| x * x).sum()`
becomes the loop a person would write: no iterator objects, no closures, no function pointers,
nothing allocated. On 20 million `i64`s that query takes the time of the hand-written loop, 13.8
ms against 13.9 ms in a release build, and 40.8 ms against 40.3 ms in a debug build, as there is
nothing for an optimizer to remove.

`break`, `continue` and `return` in the body of a `for` loop over a query do what they do in any
loop, and the answers below stop as soon as they know: `any` at the first match, `take(3)` after
three items, so a query over an endless generator ends.

## The methods

A seq does nothing until a `for` loop or an answer runs it, and runs again each time:
`let alive = enemies.where(|e| e.hp > 0)` names the query, and each loop over `alive` sees the
enemies as they are then. Only the collecting methods allocate, and their names say so.

### Shaping: each gives a seq

| Method | Gives |
|---|---|
| `where(keep)` | the items for which `keep` is true |
| `select(f)` | each item passed through `f`, of any type |
| `with_index()` | `(int, T)` pairs, numbering the items from 0 |
| `take(n)`, `skip(n)` | the first `n` items, or those after them |
| `take_while(keep)`, `skip_while(drop)` | the items up to the first that fails, or from it on |
| `step(k)` | every `k`-th item, from the first |
| `scan(seed, f)` | the running results of `f` from `seed`: running totals, running maximums |
| `concat(other)` | the items, then `other`'s |
| `zip(other)` | `(T, U)` pairs with the item of the array, slice or list `other` at the same position |
| `pairs()` | each item with the next: `a, b, c` gives `(a, b)` and `(b, c)` |
| `dedup()` | the items without those equal to the one before, as Unix `uniq` |

### Answers: each runs the seq once

| Method | Gives |
|---|---|
| `count()`, `count_where(keep)` | how many items, or how many pass |
| `any(keep)`, `all(keep)`, `contains(value)` | whether some or every item passes, or one equals `value` |
| `first_or(fallback)`, `last_or(fallback)` | the first or last item, or `fallback` when there is none |
| `find_or(keep, fallback)`, `index_of(keep)` | the first item that passes or `fallback`, its position or -1 |
| `sum()`, `average()` | the items added with `+` (any type with a `+` operator), their mean as `f64` |
| `min()`, `max()` | the smallest or largest item by `<`; there must be one |
| `min_by(key)`, `max_by(key)` | the item whose key is smallest or largest, the first of ties; `key` runs once per item |
| `fold(seed, f)` | `f` applied from `seed` through every item, as LINQ's `Aggregate` |

### Collecting: the only methods that allocate

| Method | Gives |
|---|---|
| `to_list()` | a new `[..]T` of the items, which the caller frees |
| `into(&list)` | nothing: appends the items to a list the caller owns, which, kept across frames, stops allocating once grown |
| `sorted()`, `sorted_by(key)` | a new list of the items, sorted stably by `<` or by `key` |
| `join(sep)` | new text, `[..]u8`, of `str` items with `sep` between them |

### Stored items: arrays, slices and lists

These reach the items where they are stored, so they need an array, slice or list, not a seq.

| Method | Gives |
|---|---|
| `refs()` | a seq of pointers to the items, so a query changes them in place: `for e in enemies.refs().where(\|e\| e.hp <= 0): e.respawn()` |
| `reversed()` | the items, last first, without copying them |
| `chunks(n)` | slices of `n` items, the last shorter; views of the items, not copies |
| `windows(n)` | every run of `n` consecutive items, overlapping, as views |
| `binary_search(value)` | the position of `value` in items sorted by `<`, or -1 |

`refs()` chains with every other method: `enemies.refs().find_or(|e| e.id == id, null)` finds the
enemy to change, or gives `null`.

## Compared with LINQ

The method names follow LINQ where LINQ's are good. The rest differs on purpose, after what C#,
Rust, C++ and Go programmers say about their versions of this.

- **No cost for using it.** LINQ allocates an iterator per operator and a closure per capturing
  lambda, and calls through interfaces for every item, which is why game engines and compilers
  ban it in hot code and libraries exist to work around it. Here a query costs what its loop
  costs, at every optimization level.
- **Running a query twice shows.** A seq runs where it is looped over, as a LINQ query does, but a
  seq cannot be stored, so it is never enumerated far from where it was written. To keep results,
  collect them: `to_list()`, or `into(&list)` into storage the caller reuses.
- **Loops stay loops.** `break`, `continue` and `return` work in the body. In a debug build a
  debugger steps through the lines of each method in `lib/base/seq.snail`, and of the lambdas,
  as the C written out for them keeps their line numbers.
- **The methods LINQ added late are here**: `with_index`, `min_by`, `max_by`, `step`, and the
  ones it still lacks: `scan`, `pairs`, `dedup`, `fold` with any seed type.
- **Items change in place.** LINQ copies each struct into its lambdas and cannot hand out
  references to stored items. `refs()` gives pointers to them, so `where` and `find_or` select the
  items to change, and `chunks` and `windows` are views, not copied arrays.
- **Sorting is one rule.** `sorted` and `sorted_by` are stable, as the language's `sort` is.
- **Your own operators are first class.** A generator or an `extend seq[T]` method you write is
  exactly as fast as the library's, and chains with them.

## Limits

- `reversed`, `refs`, `chunks` and `windows`, and `reverse`, `step` and `ref` loops, need stored
  items; collect a seq with `to_list()` first, or start from the array or list itself.
- `zip` pairs a seq with stored items, read by position; two generators cannot be stepped in turn.
- A query cannot be recursive: walk a tree with a stack of nodes left to visit.
- Grouping and distinct by key need a hash set or map of the keys, which the library does not
  have yet.
