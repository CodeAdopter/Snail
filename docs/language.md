# The Snail language

This is the reference for the language as implemented by `snailc` 0.1. For commands, project
files and build options, see [tooling.md](tooling.md). For calling C libraries, see
[c-interop.md](c-interop.md); for embedded files and shaders, see [shaders.md](shaders.md).

- [Source layout](#source-layout)
- [Values and variables](#values-and-variables)
- [Types](#types)
- [Operators](#operators)
- [Evaluation order](#evaluation-order)
- [Statements](#statements)
- [Functions](#functions)
- [Generics](#generics)
- [Generators and sequences](#generators-and-sequences)
- [Compile-time code](#compile-time-code)
- [Strings and printing](#strings-and-printing)
- [SIMD vectors](#simd-vectors)
- [Threads and atomics](#threads-and-atomics)
- [Attributes](#attributes)
- [Built-in functions](#built-in-functions)
- [Tune builds](#tune-builds)

## Source layout

- Blocks are delimited by indentation, using spaces only. A brace is an error, whose fix
  (`snailc check --fix`) leaves it out, or makes a `{` with a statement after it on its line the
  `:` of a one-statement block. A `;` that ends a line changes nothing, so the habit of C-like
  languages costs no build; a `;` anywhere else is an error.
- A block holding one simple statement may follow its header after a colon:
  `if count == 0: return`.
- `#` starts a comment that runs to the end of the line.
- Inside parentheses or brackets an expression may continue on the next line.
- A statement also continues on the next line when its line ends in an operator that still needs
  its right side (`+`, `-`, `*`, `/`, `%`, `&`, `|`, `^`, `<<`, `>>`, `??`, a comparison, `and`,
  `or`, `=` or a compound assignment), and when the next line starts with `.name`, a call chained
  on the line before. The continuing lines may be indented by any amount, and blank lines and
  comments may come between them:

  ```snail
  let total = price * count +
      shipping
  let arm = s.capsule(shoulder, hand, 0.03)
      .part("arms", brown)
      .mirror()
  ```
- Each file lists the files it depends on with `use`: `use geometry/vector`. Dependencies are
  loaded first. All files share one namespace, so public names must be unique across a program's
  own files, and across its libraries (`snailc names` reports clashes; see
  [tooling.md](tooling.md)).
- A program's own name comes before a library's. A library's public names arrive with the first
  file that uses it, in every file, so a program may declare a type, function, constant or global
  of a name that a library declares too. The program's files then find the program's own, of
  whatever kind it is, and the library's files go on finding the library's, which the program
  cannot name while its own has the name. A generic struct and a type that is not generic may
  share a name, so a program's `struct Map` leaves `Map[K, V]` the library's. An error between
  two types of one name says where each is declared.
- `private` before a top-level `fn`, `struct`, `union`, `enum`, `packed`, `type`, `const` or `var`
  keeps it to its file: no other file sees it, so two files, or a file and a library, may each
  have a private `helper` of their own. Inside its file a private name comes before a public one
  of the same spelling. `private` is not reserved, so it remains usable as a name.

  ```snail
  private const Step = 4
  private fn helper(x: int) -> int
      return x * Step

  fn scaled(x: int) -> int            # public: other files call it
      return helper(x)
  ```
- A `use` path is resolved from the root of the file it is written in: the main file's folder, or
  the root folder of the library the file belongs to. `use math/vec3` reads `math/vec3.snail`
  from that root, wherever the using file sits. When the first segment names a mounted library,
  the path continues inside that library: `use engine/gpu/device`. A library's name alone reads the
  library's file of the same name, when it has one: `use math` reads `math/math.snail`, which uses
  every file of the library. A leading `..` steps above the root (`use ../shared/config`), and a
  file reached that way resolves its own `use` paths from its own folder.

## Values and variables

```snail
let x = 5                  # immutable binding
var n: u64 = 0             # mutable variable
const limit = table_size() # known at compile time and folded wherever it is used
```

Every variable starts zeroed: numbers, structs, tuples and arrays of any size. A buffer that hot
code fills before reading can skip the initialization:

```snail
var scratch: [4096]u8 = undefined   # contents are unspecified until written
```

A name is declared once per block. A nested block may declare a name again, which hides the outer
one until that block ends. A function's top block shares its names with the function's parameters,
so its locals take other names, while a nested block may still hide a parameter.

Integer literals are decimal, hexadecimal (`0xFF`) or binary (`0b1010`), and a character in
single quotes (`'a'`, `'\n'`) is its code. `_` may separate digits anywhere in a number, except in
a float's exponent, without changing its value: `1_000_000`, `0xFFFF_0000`, `0b1010_0101`,
`3.141_592`.

An integer constant written without a type becomes `int` when it fits, else `i64` (`u64` above
that range), so `let big = 0x123456789A` keeps every bit. A float constant on its own becomes
`f64`; next to a float of another type it takes that type (see [Operators](#operators)). A constant
declared `f32` holds its value rounded to `f32`, so it is the same value at every use, and folding
an `f32` expression at compile time gives what the program computes at run time.

A struct built entirely from constants is itself a constant: `const Up = Vec3(0.0, 1.0, 0.0)`. It
becomes a C `static const`, and its fields may be other constants, struct constants, text, arrays
of constants and slices of constant arrays. Array and tuple constants may hold the same, so a
table such as `const Steps = [(1, 2.5), (3, 4.5)]` is initialized data in the executable rather
than something built at startup.

## Types

### Primitive types

`i8 i16 int (= i32) i64 u8 u16 u32 u64 bool f32 f64 f16 bf16 str cstr`.

Integers convert implicitly among themselves, and the value is expected to fit the type it
converts to, as a constant must (below). The `undefined` check ([tooling.md](tooling.md#checks)),
which `snailc test` has on, stops where a conversion changes the value: an `i64` above an `int`'s
range kept in an `int`, a negative `int` given to a `u64`, a `u32` above 2147483647 kept in an
`int`. A build without the check keeps the low bits, as C does, at no cost. `x as T` converts on
purpose and keeps the low bits in every build: `hash as u32`, `n as u8`.

Arithmetic on `u8` and `u16` values is done in `int`, as in C, so `a + b` on two `u8` values of
200 is 400. Its result wraps around when it goes back into their type, as `u32` and `u64`
arithmetic wraps: `b += 1` on a `u8` of 255 gives 0, and so do `let c: u8 = a + b` and
`flags = ~flags`. With an operand of another type the operation is that type's, and its result
must fit: `checksum += n` with an `int` `n` stops the check when the sum passes 255, and
`checksum += n as u8` wraps.

Converting to an enum or a packed type requires `as`. A byte slice and a `str` have the same
representation (pointer and length), so `buf[0..n] as str` reads bytes as text and `name as []u8`
gives the bytes of a text.

An integer constant must fit the integer type it takes, or it would change value silently:
`var n: int = 3000000000` is an error, and so is `1980 + b` with `b: u8`, as a constant takes the
type of the other operand. A constant written as a pattern of bits, with a hex or binary literal
or `~`, may use every bit of the type's width: `let m: i32 = 0xFFFFFFFF`, `x & ~7`.
`3000000000 as int` keeps the low bits on purpose. Types of 64 bits take every constant.

`f16` (IEEE half precision) and `bf16` (bfloat16, the upper 16 bits of an f32) are 16-bit
floating-point types for storage and for GPU code. Arithmetic on them is done in f32: each
operation converts its operands, computes in f32 (in f64 when an operand is `f64`) and rounds the
result back to the 16-bit type, to nearest with ties to even, so the CPU and the GPU produce the
same bits. An operation that mixes `f16` and `bf16` gives an `f32`. An untyped constant next to
either type takes that type. Both convert to and from the other number types implicitly or with
`as`, and a conversion from `f64` rounds directly rather than through `f32`. `x.bits` gives the
bits as a `u16` and `f16.from_bits(n)` converts them back; printing shows the value. The math
built-ins, `abs`, `min`, `max` and `clamp` accept them, and so do the atomics: `atomic_load`,
`atomic_store`, `atomic_swap` and `atomic_cas` move and compare the bits, and `atomic_add`
rounds as `+` does. Vectors of them, such as `f16x8`, are described under SIMD vectors.

### Enums

```snail
enum Axis: u8
    Horizontal
    Vertical

    fn other() -> Axis
        return (self ^ 1) as Axis
```

Members are numbered from 0 unless given values (`Capture = 4`). A member may be written without
its enum's name wherever the type is clear from context (`axis == Vertical`, `match` arms,
arguments), and anywhere its name is unique among all enums. Printing an enum prints its member's
name. `E.count` is the number of members, and `for m in E` loops over them.

### Sum types

An enum whose members carry values is a sum type: a value is one of its members, together with
what that member carries.

```snail
enum Value
    Nil
    Num(f64)
    Text(*Obj)
    Pair(left: *Value, right: *Value)

    fn weight() -> int
        match self
            Nil: return 0
            Num, Text: return 1
            Pair(l, r): return l.weight() + r.weight()

fn double(v: *Value)
    match v
        Num(ref x): x *= 2.0        # ref names the value where it is stored
        Pair(l, r)
            double(l)
            double(r)
```

- A member's values are written in brackets after its name, as types, `Num(f64)`, or as
  `name: type` to name them. A member without brackets carries nothing. The members are not
  numbered, so none takes a value after `=`.
- A value is built by naming a member: `Nil`, `Num(2.5)`, `Pair(left: a, right: b)`, with the
  values by position or by name, as a struct literal takes them. As with any enum, a member is
  written bare where the type is clear or its name is unique among all enums, and as
  `Value.Num(2.5)` elsewhere. A sum type has no literal of its own: `Value(...)` is an error.
- A `match` on a value, or on a pointer to one, has the members as its labels. A label that
  names a member's values in brackets gives each a variable in its arm: `Num(x)`, `Pair(l, r)`,
  by name as `Pair(right: r)`, with `_` for a value the arm does not use. Each is a copy of the
  value. `Num(ref x)` names the value where it is stored, so `x *= 2.0` changes it, which needs
  a subject that may be changed: a `var`, a pointer, a `ref` item. A label without brackets
  names no values, and only such labels share an arm: `Num, Text: return 1`. The rules of
  [match](#match) hold: as a statement it may leave members out, as an expression it names every
  member or has an `else`, and one that names them all and returns from every arm can end a
  function.
- `v is Num` is true if `v`, or the value that a pointer `v` points to, is that member. `a == b`
  holds when both are the same member carrying equal values, compared as a struct's fields are,
  so `v == Nil` tests for a member that carries nothing.
- A value prints as its member and what it carries: `Nil`, `Num(2.5)`, `Pair(left: 1, right: 2)`
  for values that are named.
- A value is as large as the largest member's values and a number for which member it is, a `u8`
  or the integer type written after the name, `enum Value: u16`. A member cannot carry its own
  type by value, only through a pointer or a list: `*Value`, `[..]Value`. A variable or field
  that is given no value is the first member, with its values zero.
- The values are reached only through a match, never as fields, so each use is checked against
  the member. `E.count`, `for m in E`, an array `[E]T` and `fields(E)` are for plain enums and
  structs, and `T is struct` and `T is enum` are both false for a sum type: `T is sum` is true.
  Generic code goes over a sum type's members with
  [`for m in members(T)`](#members-of-an-enum).

### Structs and unions

```snail
struct Particle
    position: Vec3
    velocity: Vec3
    bounce: f64 = 1.0          # a default, used wherever a Particle is created without it
    alive: bool

    fn speed() -> f64
        return velocity.length  # fields need no 'self.'
```

- A method changes the struct it is called on when it assigns a field, changes a list field's
  length, takes a field by `ref` or by address, or calls another method that does. Handing `self`
  to a function's pointer parameter counts only if that function writes through it, by the same
  rules, so a method that asks a helper `measure(self, p)` still only reads; a C function may
  write through any pointer. Such a method needs a value that may change: a `var`, a `ref` item, a
  pointer, or a field of one. On a `let`, a constant or a `for` loop's copy of an item it is an
  error, as assigning a field there is: a `let` never changes, and a loop's copy would change
  alone. A parameter is the function's own copy and may change. Changing a list's items or what a
  field points to does not count. Freeing is the one change a `let` allows, since it ends the
  value and gives it no other: `let json = to_json(report)` and then `json.free()` or
  `defer json.free()`, for a list and for a struct's own method called `free`. Afterwards a list
  is empty.
- A struct literal takes fields by position or by name: `Point(1, 2)`, `Point(y: 2, x: 1)`. A
  literal ending in `..value` copies the fields it does not name from `value`:
  `Style(width: 3, ..base)`. The value after `..` is evaluated first.
- A field default is a constant used by constructors that omit the field, by variables and
  globals without an initializer, by `new`, `alloc`, and by a list's new items, so a forgotten
  field never silently becomes 0.
- `union` declares a type whose fields share storage, as large as its largest field. It is meant
  to sit beside an enum recording which field is live. `Shape(circle: c)` builds one from one
  field; reading another field reinterprets the same bytes, as in C.

### Packed types

A packed type stores several fields in one integer, with the shifting and masking generated by the
compiler:

```snail
packed Cell: u16
    x: u8 : 6        # bits 0-5
    y: u8 : 6        # bits 6-11
    shape: Shape : 4 # bits 12-15
```

`Cell(3, 4, Dot)` builds one and `cell.y` reads a field. Signed fields are sign-extended when
read.

### Distinct types

`type Name = Base` creates a new type with the representation of `Base` and its own methods:

```snail
type Port = u16
    static fn default() -> Port
        return 8080
```

Integers convert implicitly to and from a distinct integer type, and numbers to and from a distinct
float type such as `type Meters = f64`: `let m: Meters = 3.5`. Arithmetic between two values of
the same distinct type, or with an untyped constant, keeps the type.

Three attributes refine how a distinct type behaves. They cost nothing at run time.

**`@bits(T)`** makes an unsigned distinct type a set of bit positions of type `T` (an integer,
enum or distinct integer type). Loops over its set bits, `.first`, `.last` and `.pop()` yield `T`,
and operators combining it with plain integers keep the set type:

```snail
enum Permission: u8
    Read
    Write
    Execute

@bits(Permission)
type Permissions = u8

for p in granted          # p is a Permission
    print("{p}")
```

**`@ordinal`** makes a distinct integer type a position: adding or subtracting an integer gives
the same type, and subtracting two values gives a plain integer (a distance):

```snail
@ordinal
type Line = i32

let next = start + 3      # a Line
let span = next - start   # an int
```

**`@display`** on a method with no arguments that returns `str` makes `print`, `write`, `format`
and string interpolation show values of the type through that method. A format spec naming a
conversion (`{value:x}`) prints the underlying number instead:

```snail
type Celsius = i32
    @display
    fn reading() -> str
        return self < 0 ? "freezing" : "above freezing"
```

### Arrays, slices and lists

- `[N]T` is a fixed-size array; `[E]T`, where `E` is an enum, has one element per member and is
  indexed by `E`. Arrays copy by value: `let b = a`. A function may return an array; the result
  lasts until the end of its statement, so it may be stored, indexed, iterated or passed, but not
  sliced or pointed into. An array is copied whole, so its items do not convert: a `[4]f64` is no
  `[4]f32`. A literal takes the items' type wanted where it is written, as in `take([0.5, 1.0])`,
  and `let a: [4]f32 = [...]` gives one kept in a variable its type.
- An `[E]T` literal may name each item's member: `const Cost: [Tower]f32 = [Spire: 9.0,
  Bomb: 6.5, else: 1.0]`. Members are named at most once, in any order, and a last `else: value`
  gives every member not named; without it every member must be named, so a member added to the
  enum is an error until each such table gives it a value, where a plain literal would silently
  shift. The items are evaluated in the enum's order. The `else` value is used for several items,
  so it is a constant, a plain string or a literal of them.
- `[]T` is a slice (pointer and length). `xs[a..b]` views the items from `a` up to `b`, which
  it excludes, so it holds `b - a` items; `xs[a..=b]` includes `b`.
- `[..]T` is a list that grows as items are pushed. A zeroed list is empty, so lists need no setup
  as locals or fields, and `[]` is an empty list wherever one is wanted, as in
  `list_dir(path) or []`. Items where a list is wanted are a new list holding them, as in
  `var primes: [..]int = [2, 3, 5]`, `return [first, second]` or `Deck(cards: [7, 8, 9])`: the
  program owns it and frees it, like any list. A constant or a field's default cannot be one,
  since such a list is made while the program runs: a constant is an array (`const Primes =
  [2, 3, 5]`), and a field is filled where its struct is made. Methods: `push(v)`, `pop()`,
  `add()` (a pointer to a new zeroed item), `insert(i, v)` (puts `v` at index `i`, 0 to `len`,
  and moves the items from there on up by one),
  `remove(i)` (preserves order, returns the item), `swap_remove(i)` (moves the last item into
  `i`'s place and returns the removed one: constant time, but the order changes), `retain(keep)`
  (keeps, in order, the items for which `keep` is true, as in `enemies.retain(|e| e.hp > 0)`, in
  one pass), `resize(n)`, `reserve(n)`, `clear()` (keeps capacity), `free()` and `sort()`. Lists
  index, slice and iterate like slices, expose `len`, `cap` and `ptr`, and pass wherever a slice
  of their items is expected. Copying a list copies its handle, not its items. A pointer from
  `add()` is valid until the list next grows.
- An index expression or assigned value that calls a function is evaluated before the list's
  storage is located, so a call that grows the list is safe there.
- An array literal takes the element type expected where it is used (`total([0.5, 1.0])` passes
  `f32` values to a `[]f32` parameter), otherwise its first item's type. Literals nest:
  `[[1, 2], [3, 4]]`.

### Pointers

`*T` is a pointer. Pointers dereference automatically on `.` and in `for`, and a list or slice
reached through a pointer indexes and measures like the list itself. `new T` allocates a zeroed,
cache-line-aligned `T`.

### Tuples

`fn divide(a: int, b: int) -> (int, int)`, `return q, r`, `let (q, r) = divide(7, 2)`. Elements are
read by number, `t.0` and `t.1`, and `t.0.1` reads element 1 of element 0. A tuple type has two or
more elements; a single type in parentheses, `(int)`, is that type.

### Optional values

`T?` holds a `T` or nothing, so a function that can fail says so in its type, and the caller looks
before it uses the value:

```snail
fn port_of(text: str) -> int?
    if text.len == 0: return null           # null is none
    return parse_int(text)                  # a T becomes a T? where one is wanted

let port = port_of(text) or 8080            # the value, or the one after or
let port = port_of(text) or return          # or leave: return [value], break, continue
let port = port_of(text) or panic("no port in {text}")
if port_of(text) == null: print("none")
let (value, ok) = port_of(text)             # both parts, as of a tuple
```

- `?` applies to the whole type before it: `[]u8?` is an optional slice, and a slice of optionals
  is `[](u8?)`. A type that can be null already (a pointer, a `cstr`, a function value) takes no
  `?`, and neither does a `T?`.
- A `T?` takes a `T` or `null` wherever one is wanted: a return, an argument, a field, a variable.
  It starts as none, as every variable starts zeroed.
- `a or b` after a `T?` gives `a`'s value, or `b` when there is none: a `T`, or another `T?` to try
  in turn (`a or b or 0`). `a ?? b` reads the same. After `or` may also come `return` (with a value
  or not), `break`, `continue` or a call that gives nothing, such as `panic(...)`, which runs when
  there is none; a call that returns there panics, as there is no value to go on with.
- The statement and call forms of `or` also work after a value that can be null, as in
  `let node = find(key) or return`, and after a `bool`, which runs them when it is false:
  `write_text(path, text) or return false`. `a or b` of two pointers is the `bool` it always was.
- A `T?` compares with `null` only, has no fields, and does not print by itself: print its value,
  `{port ?? 0}`.
- A call that gives a `T?` cannot stand alone as a statement: use what it gives, or drop it with
  `let _ = call()`, as many times in a block as needed, since `_` names nothing. Unpacking it drops
  its flag only with its value: `let (_, ok) = f()` tests, but `let (value, _) = f()` is an error,
  as the value may not be real; write `f() or fallback`.

### Function values

A parameter of type `fn(int) -> bool` accepts a function's name or a lambda: `|i| i < limit`. A
lambda's parameter types come from the function type it is passed to, or are written out:
`|u: f64, v: f64| origin + right * u + up * v`. Its body is one expression, or one assignment when
it returns nothing (`|i| total += i`), and it captures surrounding variables by reference,
including the fields of `self`.

A function value may be stored in a field, global, array item, list item or `var` only when it
captures no variables, so it can never outlive what it refers to: a function's name, `null`, a
lambda using only its parameters, or a value read from another such place. A struct constant may
hold function names. Inside a method, a field holding a function value is called directly. Function
values cannot be placed in tuples. A parameter may default to `null` and be compared with it.

A function may keep a parameter of a function type, as a web app keeps the handler that
`app.get("/items", list_items)` gives it. The parameter is then kept, and every call must pass it
such a value: a function's name, a lambda using only its parameters, or a kept parameter of its
own caller, which is then kept too. A lambda that captures a variable is an error at the call, as
in `'Box.set' keeps 'g', so it needs a value that reaches no variables`. A function that keeps a
parameter cannot itself be a function value, since calls through the value could not be checked.

```snail
struct Button
    on_click: fn()

    fn listen(handler: fn())
        on_click = handler                  # keeps handler

fn beep()
    print("beep")

fn main()
    var b: Button
    b.listen(beep)                          # a function's name: fine
    b.listen(|| print("click"))             # a lambda using no variables: fine
```

#### Returning function values

```snail
fn adder(n: int) -> fn(int) -> int
    return |x| x + n                    # keeps a copy of n

fn by_key[T, K](key: fn(T) -> K) -> fn(T, T) -> bool
    return |a, b| key(a) < key(b)

fn descending[T](less: fn(T, T) -> bool) -> fn(T, T) -> bool
    return |a, b| less(b, a)

let add5 = adder(5)
print(add5(10))                         # 15
players.sort(descending(by_key(|p| p.score)))
```

- A named function or method may return a function value. A lambda written in its return
  statement keeps a copy of each variable it captures, made as it returns, so `n` above may
  change or end afterwards. Captured `self` is copied as the pointer it is; a `ref` parameter's
  value is copied. A copy that the lambda changes stays changed for later calls of that value.
- The copies live in storage on the caller's stack, which every call passes for them and which
  lasts until the end of the caller's block, as a capturing lambda's variables do. Nothing is
  allocated. So the value a call gives may be called (`adder(1)(2)`), kept in a `let`, passed to a
  parameter or returned again, but not stored in a field, global, array, list or `var`.
- A function returns a lambda written in the return statement, a call of a function that returns
  a function value (which then uses the returning function's own storage), a parameter, or a
  value that reaches no variables. Returning a local that holds a lambda is an error, as the
  lambda would reach the function's variables after they end. For the same reason a returned
  lambda cannot keep a copy of a local holding a capturing function value, and a returned call
  cannot be given one.
- Function types and lambdas cannot give function values (`fn(int) -> fn(int) -> int` is an
  error), as a call through a function value could not know how much storage to give.

## Operators

Operators bind as in Python, not C: bitwise operators bind tighter than comparisons, so
`x & mask == 0` means `(x & mask) == 0`. Logical operators are written `and`, `or`, `not`.
Conditions accept bools, integers (non-zero is true) and pointers.

| Precedence, tightest first | Notes |
|---|---|
| `f(x)` `a[i]` `a.b` | calls, indexing, members |
| `-x` `~x` `&x` `*p` | unary |
| `x as T` | conversion: `a * b as u64` converts only `b` |
| `*` `/` `%` | |
| `+` `-` | |
| `<<` `>>` | as in C: `1 + 2 << 1` is `6` |
| `&`, then `^`, then `\|` | above the comparisons, unlike C |
| `==` `!=` `<` `<=` `>` `>=` `in` `not in` | comparisons chain as in Python: `a < b < c` is `a < b and b < c`, with `b` evaluated once and `c` only when `a < b` holds; `in` does not chain ([searching with in](#searching-with-in)) |
| `not` | `not x == 6` is `not (x == 6)` |
| `and`, then `or` | |
| `a ?? b` | `a` unless it is null, else `b`; groups to the right |
| `c ? a : b` | |

The generated C is always fully parenthesized.

- An untyped constant shifted by a run-time amount is 64 bits wide, so `1 << n` does not overflow.
- Integer arithmetic that overflows wraps around, in signed types as in unsigned ones: on `int`
  values `2147483647 + 1` is `-2147483648` in every build, and nothing is compiled as if an
  overflow could not happen. A signed overflow is still a likely bug, so the `undefined` check
  ([tooling.md](tooling.md#checks)), which `snailc test` has on, stops at one. `wrapping_add`,
  `wrapping_sub` and `wrapping_mul` say that the wrap is meant, and no check stops at them.
- `x in c` searches `c` ([searching with in](#searching-with-in)); with an integer on the right,
  `i in bits` tests whether bit `i` is set.
- `a ?? b` gives `a` unless it is null, and otherwise `b`, which must have `a`'s type. It applies
  to the values that can be null: pointers, `cstr`, distinct types over pointers, C function
  pointers and function values, and to a `T?`, where it gives the value or `b`
  ([optional values](#optional-values)). `a` is evaluated once and `b` only when `a` is null, so
  `node.next ?? &sentinel` and `f ?? default_handler` cost one test.
- A float constant takes the type of the float it meets, so `f32` code stays `f32`: with `a: f32`,
  `a * 2.0` and `clamp(a, 0.0, 1.0)` are `f32` and written as `2.0f` in the C. Mixed with an
  integer, a float constant is `f64`, unless the result is combined with an `f32` or used where
  one is expected: with `i: int`, `a * (i + 0.5)`, `let x: f32 = i / 4.0` and an `f32` argument
  `i * 0.25` all compute in `f32`, rather than in `f64` converted back. Next to `f16` or `bf16`
  it stays `f64`, which holds integers those types cannot.

### Searching with in

`x in c` is whether `c` holds `x`, and `x not in c` is the opposite. What `c` is decides how it
is searched:

| `c` | `x in c` is |
|---|---|
| a list written in place, `[a, b, c]` | `x == a or x == b or x == c`, stopping at the first that holds; no array is made |
| a range, `lo..hi` | `lo <= x and x < hi`: the values `for i in lo..hi` counts through |
| a range, `lo..=hi` | `lo <= x and x <= hi`, so `t in 0.0..=1.0` holds at 1.0 |
| an array, slice or list | whether an item equals `x`, searched first to last |
| a `str` | for an integer, whether the text has that byte; for a `str`, whether it occurs in the text |
| a type with a `contains` method | `c.contains(x)`: base's `Map`, `Set` and `Pool`, lib/math's `Rect` and `Aabb`, a seq with base/seq |
| an integer | whether bit `x` is set |

```snail
if state in [Idle, Walk]: idle_time += dt   # the members of state's enum, written bare
if c in " \t\n": continue                   # a byte of the text
if "ss" in name: print("hiss")              # a piece of the text
if key not in seen: seen.add(key)           # seen.contains(key), a Set[str] from base/maps
if mouse in button: hovered = true          # button.contains(mouse), a Rect from lib/math
if t in 0.0..=1.0: draw(t)
```

`x` is evaluated first, once. Each comparison is the one written out would be, so numbers of
different widths, enum members, text by its bytes and structs field by field (or with their own
`==`) compare as they do elsewhere, and the items of a list or range written in place take `x`'s
type, as the other side of `==` does. A range works for any type with `<=` and `<`: integers,
floats, `str` and a struct with those operators. Items are searched with a loop as `for` would
make, which over a string literal clang turns into a test of bits, and the bytes of other text
with `memchr`; a `Set` or a sorted array with binary search is faster for many lookups among many
items. A type joins in by declaring `fn contains(x: T) -> bool`, which `in`
calls with `x` as its argument.

### Operator functions

A top-level function named after an operator defines that operator for a struct. Either operand
may be the struct:

```snail
fn +(a: Vec3, b: Vec3) -> Vec3
    return Vec3(a.x + b.x, a.y + b.y, a.z + b.z)

fn *(s: f32, v: Vec3) -> Vec3
    return Vec3(v.x * s, v.y * s, v.z * s)

fn -(v: Vec3) -> Vec3                   # one parameter: unary minus
    return Vec3(-v.x, -v.y, -v.z)
```

At least one operand must be a struct, so numbers keep their own operators. The function whose
parameter types match exactly is chosen; constants convert as for any call. `!=` without its own
function is `not ==`, and `a += b` evaluates `a` once. Methods also apply to values that are not
variables: `(a - b).length`.

A struct without an `==` or `!=` function of its own compares field by field: `a == b` holds when
every field is equal, a `str` by its bytes and a nested struct field by field. A struct with a
list, slice, array or union field needs its own `==`, as such a field could mean its handle or
its items. Two values of a [sum type](#sum-types) are equal when they are the same member
carrying equal values.

## Evaluation order

Snail evaluates left to right as written: a call's arguments, a struct literal's fields and an
operator's operands. C leaves this order unspecified and clang evaluates arguments right to left,
so the compiler holds values in temporaries where needed: `Vec3(rng.next(), rng.next(),
rng.next())` draws x first. Named arguments and fields are evaluated where they are written and
then passed in parameter order.

## Statements

`if` / `elif` / `else`, `while`, `loop`, `break`, `continue`, `return`, `defer`, `with`, `match`.

### Loops

- `for i in 0..n` iterates a range. `lo..hi` stops before `hi`, so `0..n` gives `n` values,
  the indices of `n` items, and `0..mid` and `mid..n` split them with nothing counted twice.
  `lo..=hi` includes `hi`: `for i in 1..=n` counts from 1 to `n`, and `for c in 'a'..='z'` gives
  every lowercase letter. An empty range (`5..5`, `5..=4`) runs no passes. A range that includes
  its type's largest value, such as `0..=255` on a `u8`, ends there instead of wrapping around.
- `for d in Dir` iterates the members of the enum `Dir` in declaration order, whatever their
  values, as an array of them would be iterated.
- `for bit in mask` iterates the set bits of an unsigned integer, lowest first, as `int` (or the
  position type of a `@bits` set).
- `for x in array`, `for i, x in array` iterate arrays, slices and lists, with an optional index.
  The item is a copy. `for ref x in xs` (or `for i, ref x in xs`) names each item where it is
  stored instead, so `x.hp -= 1` or `x = Enemy(...)` changes the item itself, as through a `ref`
  parameter. It needs items that may be changed, as `xs[i] = v` does: any slice's or list's, or an
  array's when the array is a `var`. A list's items move when it grows, so a loop that pushes onto
  the list it walks must not keep using its `ref` item afterward.
- `for c in text`, `for i, c in text` iterate the bytes of a `str` as `u8`, so text beyond ASCII
  yields its UTF-8 bytes. A `cstr` is not measured; loop over `str(text)`.
- `reverse` after the sequence walks the same items last first, without copying or reversing
  the sequence: `for i in 0..8 reverse` counts from 7 down to 0, `for c in "potato" reverse`
  starts at `'o'`, and set bits come highest first. An index variable still gives each item's
  position: `for i, x in [10, 20, 30] reverse` yields `2, 30` first. `reverse` is not reserved,
  so it remains usable as a name.
- `step k` after a range, array, slice, list or `str` visits every k-th item from the first:
  `for i in 0..10 step 3` yields 0, 3, 6 and 9, and with `reverse` the same items last first
  (9, 6, 3, 0). The step is an integer evaluated once, before the loop; a constant step must be
  positive, and any other step that is not positive stops the program with its line. A stepped
  range never forms a value past its end, so a `u8` loop up to 255 cannot wrap.
- `for piece in text.split(sep)` gives the pieces of `text` between occurrences of `sep`, a
  `str` or a byte such as `','`, keeping empty pieces: `"a,,b"` gives `"a"`, `""` and `"b"`.
  `text.split()` splits at runs of whitespace and gives no empty pieces. The pieces are found as
  the loop runs and are views into `text`, so nothing is allocated; `split` is therefore used
  only as a loop's sequence. An index variable counts pieces. `reverse` applies to a byte
  separator and to `split()`, where the pieces from the end are the same; a `str` separator
  such as `"::"` can overlap itself (`":::"`), so it is not reversed. An empty separator stops
  the program with its line.
- `where cond` runs only the passes whose condition holds: `for item in items where item.active`.
  The condition sees the loop's variables, including an index and unpacked names, and is
  evaluated once per pass. `reverse`, `step` and `where` may follow a sequence in any order, and
  none of them is reserved.
- `for (x, y, size) in [(24.0, 70.0, 1.4), (34.0, 58.0, 0.8)]` unpacks tuples.
- `@unroll` on the line before a `for` asks clang to unroll the loop fully when its trip count is
  known at compile time. A small array indexed by the loop variable, such as a GPU thread's
  accumulators, then stays in registers (see [gpu.md](gpu.md#registers-and-unrolling)).

### match

```snail
match shape
    Dot: return 0
    Line, Box: return 4
    else: return -1
```

A `match` becomes a C `switch`, or an `if` chain when an arm breaks out of an enclosing loop. A
`match` that names every member of its enum and returns from every arm can end a function
without a final `return`; a value outside the enum takes the last arm. As an expression, each arm
gives a value:
`let h = match kind` with arms `Pine: 16.0` and `Birch, Cedar: 13.0`. Only the chosen arm is
evaluated, and an `else` is required unless every enum member is named. The expression ends with
its last arm, so it is the last thing in its statement: the value of a `let`, an assignment, a
`return`, a `=>` body or another match's arm (`0: match b`, with its arms indented under it). It
cannot stand inside brackets, such as a call's arguments, where line breaks do not count: give its
value a name with `let` first.

A `match` on a value of a [sum type](#sum-types) names its members, and a label may give names
to the values its member carries: `Num(x): total += x`.

As a statement, a `match` need not name every member: a value that no arm names runs nothing.
Snail has no `pass`, so an arm or `else` with nothing to do is left out; an empty loop body is
`continue`, and an empty function body is `return`.

A `match` on a `str` names texts known at compile time, string literals or string constants, and
tests them in turn: `match command` with arms `"quit", "q": running = false` and `else: help()`.

An arm's label is `label: statement` on one line, or the label alone with the arm's block indented
on the lines below it. A label may be a range of integers or characters: `lo..hi`, which like
every such range excludes `hi`, or `lo..=hi`, which includes it:

```snail
match index
    0: read_pieces(field)
    1..4: read_meta(field)          # 1, 2 and 3
    else: return false

match c
    '0'..='9': skip_squares(c - '0')
    'a'..='z', 'A'..='Z': place(c)
```

Labels and ranges may not overlap, and a range may not be empty. An enum's cases are named, not
given as a range. In a `switch` a range becomes a C case range.

### defer and with

`defer stmt` runs `stmt` however its block is left (falling off the end, `return`, `break` or
`continue`), later defers first. A `return` evaluates its value before deferred statements run. A
`defer` followed by an indented block defers the whole block. A deferred statement may not
return, break, continue or declare a name.

`with value` opens a block and calls `value.end()` however the block is left, for resources that
must be closed: `with ui.row(gap: 8)` with the row's contents indented beneath. `with name = value`
binds the value inside the block. Neither has a run-time cost: the deferred code is emitted at
each exit.

### init

`init` blocks run once at startup, dependencies first, typically to build tables.

### test

A `test` block checks the code beside it. Its title says what it checks, and its body fails the
test with a failed `assert`, a `panic` or a crash:

```snail
fn total(points: []int) -> int
    var sum = 0
    for p in points
        sum += p
    return sum

test "an empty list adds to zero"
    var none: [..]int
    assert(total(none.ptr[0..0]) == 0)
```

`snailc test` builds the test blocks and runs each one in a process of its own (see
[tooling.md](tooling.md#tests)). A test also fails if it ends with memory it allocated, never
freed and can no longer reach, so it frees what it makes: `defer words.free()` on the line after
`var words = words_of(text)` ([tooling.md](tooling.md#leaks)). Every other command checks test
blocks for errors but leaves them out of the program, so they cost a normal build nothing. A test sees every declaration of the
program, its file's `private` ones included. Its title is plain text, used once per file. `test`
is not a keyword: a function or variable may still be called `test`.

A `fuzz` block is a test whose body is given bytes, `data: []u8`, and must not crash, panic or
fail an assert on any of them. `snailc fuzz` feeds it inputs that libFuzzer makes up, and
`snailc test` runs it on the inputs saved in its folder, `fuzz/<file>-<title>` beside the file:
the crashes found and inputs written by hand (see [tooling.md](tooling.md#fuzzing)):

```snail
fuzz "json reads any text"
    var json = JsonReader(text: str(data))
    defer json.free()
    var p = json.read[Player]() or return
    free_json(&p)
```

## Functions

- `main` is where the program starts. It takes no parameters, or the command line's arguments
  after the program's name, as UTF-8 on every platform:

  ```snail
  fn main(args: []str)
      if args.len == 0: print("usage: greet <name>...")
      for name in args: print("hello {name}")
  ```

  `fn main() -> int` returns the exit code, as `exit(code)` gives it from anywhere.
- A function whose body is one value may give it after `=>`. Without `-> T`, the value's type is
  the result type. It is found from the body the first time something names the function, so the
  function may use one declared after it. A value that gives nothing, such as a call of a function
  that gives nothing, makes a function that gives nothing, and so does an assignment. The value may
  go on to the next lines after a `=>` that ends a line. Methods, operators and generic functions
  take the form too.

  ```snail
  fn area(w: f64, h: f64) => w * h                  # gives an f64
  fn label(n: int) -> str => n == 1 ? "one" : "many"
  fn greet(name: str) => print("hello {name}")      # gives nothing
  fn reset() => count = 0
  fn +(a: Vec2, b: Vec2) => Vec2(a.x + b.x, a.y + b.y)
  ```

  A function whose `=>` body calls itself, directly or through other such functions, names its
  result type, since the body cannot give a type it needs itself; so does one taking a `seq`,
  which is written out where it is called.
- Function declarations written as other languages write them are errors that name the Snail
  form, most with a fix for `snailc check --fix`: `def`, `func`, `function` or `fun` for `fn`, a
  result type before the name (`int sum(...)`), no keyword (`main()`), and `returns int` for
  `-> int`.
- Parameters may have defaults: `fn noise(duration: f32, q: f32 = 1.0, gain: f32 = 0.5)`. Calls
  omit them or name the ones they set: `noise(0.1, gain: 0.2)`.
- `ref` parameters pass by reference: `fn bump(ref x: int)`, called as `bump(ref count)`.
- Methods without arguments may be read like fields: `axis.other`, and inside the type's own
  methods by the bare name when no local, constant, global, function or type has it: `other`.
  Static methods without arguments may be read like constants: `Port.default`.
- `extend Type` adds methods to a type declared in another file, so a large type can be split by
  topic. Extension methods are identical to methods in the type's body and compile to the same C.
- A built-in function's name cannot be reused, since the new function would hide the built-in for
  the whole program. A method may share one: inside its type a bare call of the name is the
  method when its arguments fit it and otherwise the built-in; `self.name(...)` is the method.

## Generics

```snail
fn largest[T](xs: []T) -> T
    var best = xs[0]
    for x in xs
        if x > best: best = x
    return best

fn apply[T, U](x: T, f: fn(T) -> U) -> U
    return f(x)

largest([3, 1, 4])          # T is int
largest(speeds)             # T is f32 for a [..]f32
largest[i64]([3, 1, 4])     # T given
apply(21, |x| x * 2)        # T is int, and U is int from the lambda's body
```

- Type parameters are bare names in the brackets after a function's name, before any compile-time
  values: `fn scaled[T, k: int](x: T) -> T`. They stand for any type in the signature and the
  body.
- A call infers the type arguments from its arguments, matching each parameter's type as written
  against the argument's type: `[]T` takes the items of an array, slice or list, `*T` what a
  pointer points to, `fn(T) -> U` the parameter and result types of a function value. A typed
  value decides over an untyped constant, so `pick(2, half)` with `half: f32` gives `T = f32`. A
  lambda is checked after the other arguments, so its parameters take the types they gave, and
  a result type that nothing else gives comes from the lambda's body.
- Type arguments may be given instead, in the brackets before any compile-time values:
  `scaled[f32, 3](0.5)`. A type argument is any type: a name, `*Node`, `[..]str`, `[]u8`, `[4]f32`,
  `int?` or `(int, str)`, as in `json.read[[..]Player]()`.
- Each list of type arguments used makes one instance of the function, compiled as if the
  function had been written for those types, so a generic function costs what a hand-written one
  does. A type argument must support what the body does with it: an error in an instance names
  the instance and the call that needed it, as in `no operator > for P and P; in largest[P],
  called at line 13`.
- A generic function named where a function value is expected takes its type arguments from the
  expected type: `xs.sort(less)` with `fn less[T](a: T, b: T) -> bool`. Given its type arguments,
  it is a function value anywhere: `let f = describe[Shop]`, or `spawn(run_job[Shop], &job)` to
  start that instance on a thread.
- Methods may be generic too: `fn get[T](key: str) -> T`.
- `T is int` tests a type at compile time. `T is struct`, `enum`, `sum` (a sum type), `integer`
  (any integer type, or a distinct type over one), `float`, `list`, `slice`, `array`, `optional`
  (a `U?`), `pointer` and `tuple` test its kind; a kind word other than `struct` and `enum` is a
  kind only where no type of that name is declared. A sum type is neither a struct nor an enum to
  these tests. After a value, `v is Num` asks which member of a [sum type](#sum-types) it is, as the
  program runs. A generic helper takes the element type from what it is
  given, as `fn first[U](xs: []U)` does from an array or a list, or `fn fill[U](p: *[..]U)` from
  a pointer to a list. In an instance, a branch the test rules out is not checked, so it may hold
  code for other types, and an `if` decided to return ends its block:

  ```snail
  fn hash_of[T](x: T) -> u64
      if T is int: return mix(0, x as u64)        # the int instance stops here
      if T is str: return hash_text(x)
      var h: u64 = 0
      for f in fields(T)                          # any struct, field by field
          h = mix(h, hash_of(x.(f)))
      return h
  ```

### Generic structs

```snail
struct Stack[T]
    items: [..]T

    fn push(x: T)
        items.push(x)

    fn map[U](f: fn(T) -> U) -> Stack[U]
        var out: Stack[U]
        for x in items
            out.push(f(x))
        return out

var s: Stack[int]
s.push(3)
let halves = s.map(|x| x / 2.0)     # a Stack[f64]
let p = Pair(1, "one")              # a Pair[int, str], from struct Pair[A, B]
let q: Pair[f32, bool] = Pair(0.5, true)
```

- A struct with type parameters, `struct Pair[A, B]`, is written `Pair[int, str]` as a type and
  makes one struct type per list of type arguments. Its fields and methods use the parameters.
  Inside its methods, `Stack` alone is the instance being checked.
- A struct literal infers the type arguments from the type expected there, from a `..base` value,
  or from its values matched against the fields' types; `Pair[int, str](1, "one")` gives them.
  `Stack[int].of(3)` calls a static method of an instance.
- Each instance's methods are checked only once something calls them, so a type argument needs to
  support only the methods used: a `Stack[Enemy]` compiles while its `total()` would need a `+`
  for `Enemy`, until it is called. Errors in a method name the instance, as in
  `in Stack[Enemy].total, called at line 15`.
- A field may point to its own instance: `next: *Node[T]`.
- An `extend` block cannot add methods to a generic struct; they go in its declaration.
- A generic struct may share its name with a type that is not generic, as C#'s `List<T>` does with
  `List`: `Box[int]` names the generic one and `Box` alone the other.

## Generators and sequences

```snail
fn evens(limit: int) -> seq[int]
    for i in 0..limit step 2
        yield i

fn where[T](src: seq[T], keep: fn(T) -> bool) -> seq[T]
    for x in src
        if keep(x): yield x

fn total(src: seq[int]) -> int
    var t = 0
    for x in src
        t += x
    return t

for e in evens(10): print(e)
print(total(where(evens(100), |x| x % 3 == 0)))
for e in where(enemies, |e| e.hp > 0): print(e.name)
```

- `seq[T]` is a sequence of `T`. A generator is a function that returns one: `yield value` gives
  its next item, and a plain `return`, or the end of its body, ends it. A method may be a
  generator: `fn alive() -> seq[Enemy]` on a `World`.
- A parameter of type `seq[T]` takes a seq, or the items of an array, slice, list or `str`
  (`seq[u8]`). A function with such a parameter consumes or transforms a sequence, as `where`
  and `total` above do.
- A seq is not a value at run time. Every call of a generator, or of a function taking a seq, is
  written out where it is used: a `for` loop over a generator runs the generator's body in place,
  each `yield` running the loop's body with the item, and a loop over a seq parameter runs the
  argument's code in turn. A chain of them compiles to one nest of plain loops in the function
  that loops over it, with no iterator object, state machine, function pointer or allocation, at
  any optimization level. A lambda given to such a function is written out in place too, unless
  the function keeps or passes it on as a value.
- `break`, `continue` and `return` in the body of a loop over a seq do what they do in any loop,
  and the generators' deferred statements run when the loop is left early. A generator's own
  `return` ends only its sequence.
- `let alive = where(enemies, |e| e.hp > 0)` names a seq: each loop over `alive` runs it again,
  so a seq that reads changing data sees the data as it is then. A seq cannot be held in a `var`,
  field, global, list, array, slice, tuple or pointer, given to or by a function value, printed,
  or captured by a lambda that becomes a function value.
- A loop over a seq may have an index (`for i, x in s`), unpack tuples and take `where`. Its items
  are made one at a time, so `reverse`, `step` and `ref` do not apply.
- A generator or function taking a seq cannot call itself, directly or through others, as
  writing it out would never end; walk a tree with a stack of nodes left to visit instead. It
  cannot return a function value either.

### Methods of every sequence

```snail
extend seq[T]
    fn keep(test: fn(T) -> bool) -> seq[T]
        for x in self
            if test(x): yield x

    fn tally() -> int
        var n = 0
        for x in self
            n += 1
        return n

print(enemies.keep(|e| e.hp > 0).tally())
```

- `extend seq[T]` adds methods to every array, slice, list, `str` and seq: `self` is the
  receiver as a `seq[T]`, and `T` its items' type. They chain, as each may give a seq, and may be
  generic over types of their own: `fn map[U](f: fn(T) -> U) -> seq[U]`. A receiver reached through
  a pointer is looped over through it.
- A type's own methods and the built-in ones (`push`, `sort`, `split`, ...) come first. Inside a
  seq method, other seq methods are called through `self`, as `self.keep(test).tally()`, so a
  bare name keeps its meaning there: `min(a, b)` is still the built-in.
- `extend []T` adds methods to every array, slice and list, with `self` their items as a `[]T`,
  so a method may index, slice and name them in place: `for ref x in self: yield &x` gives
  pointers to the stored items. Such methods come before those of `extend seq[T]`. One that
  gives or takes a seq is written out where it is called; any other is compiled once per item
  type, as a generic function is.
- `use base/seq` gives the query methods of [lib/base/seq.snail](../lib/base/seq.snail), written
  this way: `where`, `select`, `take`, `count`, `sum`, `min_by`, `to_list`, `refs`, `chunks` and
  more (see [queries.md](queries.md)).

## Compile-time code

```snail
fn step[along: Axis](mask: u64) -> u64
    return along == Horizontal ? mask << 1 : mask << 8   # becomes `mask << 1` in step__Horizontal

fn walk[along: Axis](grid: *Grid, depth: int) -> int
    ...
    total += walk[along.other](grid, depth - 1)          # recursion switches the copy

walk[grid.axis](grid, 8)                                 # a run-time value dispatches to a copy
```

- Compile-time parameters (in brackets) may be enums, bools or integers. Each value used produces
  one copy of the function, with the parameter a constant, so branches on it are resolved before
  clang sees the code.
- Compile-time parameters pass through by name: inside `walk`, calls to other functions with an
  `along` parameter receive it without repeating it.
- Passing a run-time value where a compile-time one is expected selects among the copies at run
  time.
- A function whose body is a single `return` runs at compile time when its arguments are constant.
- `if`, `match` and `?:` on compile-time values keep only the live branch.
- Only functions reachable from `main` and the `init` blocks are compiled.

### Fields of a type

`for f in fields(T)` goes over a struct's fields at compile time: the body is written out once per
field, each copy with its own field's type, so one function can save, compare, hash or print any
struct and costs what the same code written by hand for each field costs.

```snail
struct Player
    name: str @json("player_name")
    hp: int
    speed: f64 @skip

fn describe[T](x: T)
    for f in fields(T)
        if f.has("skip"): continue
        print("{f.index} {f.name} = {x.(f)} as {f.tag("json")}")
```

In each copy, `f.name` is the field's name as text, `f.index` its place from 0, `x.(f)` the field
of `x` (read or assigned, typed as the field), `f.has("skip")` whether the field carries `@skip`,
and `f.tag("json")` the text of `@json`'s argument, or `""` without one. Any attribute on a field
that is not one of the compiler's is a tag, there for a library to read this way. `break` and
`continue` work as in any loop. `T` is a struct's name, or a type parameter bound to a struct.
`fields` is not reserved: a program's own function called `fields` takes values, and `fields` of a
type stays the built-in.

An `if` whose condition is known at compile time, such as `f.name == "hp"` or `f.has("skip")`,
keeps only its live branch, and in a copy of a fields loop or an instance of a generic function the
other branches are not checked either: `if f.name == "hp": x.(f) += 1` adds to `hp` alone, though
the other fields are text or floats. Elsewhere every branch is checked.

### Members of an enum

`for m in members(T)` goes over the members of an enum or a [sum type](#sum-types) the same way:
the body is written out once per member. A library reads commands, or saves and loads any sum type,
with one generic function.

```snail
enum Command
    Run(RunOptions) @help("run a script")
    Add(name: str, force: bool)
    Version @help("print the version")

# Makes `into` the member called `name`, and returns false if there is none.
fn pick[T](name: str, into: *T) -> bool
    for m in members(T)
        if name == m.name
            *into = m.value
            return true
    return false

fn describe[T](x: T)
    for m in members(T)
        if x is m: print("{m.index} {m.name} carries {m.count} values: {m.tag("help")}")
```

In each copy, `m.name`, `m.index`, `m.has("help")` and `m.tag("help")` are as for a field: a tag
is written after a member, or on the line before it. `m.count` is how many values the member
carries, 0 for every member of a plain enum. `m.value` is a `T` that is the member, each value it
carries at its default, and `x is m` tests whether `x` is the member. `x.(m)` is what `x` carries:
the value itself if the member carries one, as a `RunOptions` for `Run`, and a struct of the
values if it carries more, with the fields `name` and `force` for `Add`, or `_0`, `_1` for values
without names. It is read or assigned in place, and only in a copy where `m.count` is not 0, so
test `m.count` or `m.name` first. Nothing checks that `x` is that member: as with a union, reading
what another member carries gives its bytes, so make the value with `m.value` or test it with
`x is m` before.

## Strings and printing

`str` is a pointer and a length, so it may hold any bytes, a zero byte (`"\0"`) included:
interpolation, `+`, `print`, `write` and `format` keep every byte. Strings support slicing
(`s[a..b]`, or `s[a..=b]` with `b`),
comparison (`s == "go"`, and `<`, `<=`, `>`, `>=` by their bytes, so a list of `str` sorts with `sort()`) and
indexing (`s[i]` is a `u8`), and convert with `parse_int(s)`, `parse_hex(s)` and `parse_float(s)`. A
`cstr` passes wherever a `str` is expected and is measured there; `str(bytes)` reads a `[]u8`, such
as a file's contents, or a `[N]u8`, such as a digest, as text without copying.

```snail
print("frame {frame} took {ms:8.1} ms, key {key:016X}")
```

`print` interpolates values, with optional printf-style widths and conversions, and ends the
line; `write` does not. A float with no precision prints as the shortest text that reads back as
its value, `0.1` or `100.0`, as Python writes it. Interpolated values are evaluated left to right,
each exactly once. Text beyond ASCII is stored as UTF-8 bytes, so `.len` counts bytes.
`print(a, b, c)` prints its values with a space between them, as `print("{a} {b} {c}")` does. A struct prints as its name and its
fields, `Item(name: coin, at: Vec(x: 0.5, y: 1.0))`, a value of a sum type as its member and
what it carries, `Num(2.5)`, a tuple as its items, a list or slice as its length and a pointer as
its address; a union cannot be printed whole.

Text of several lines is a `"""` block. The opening quotes end their line, the text is the lines
below, and the closing quotes start a line of their own, after which the statement goes on:

```snail
const Script = """
    fn fib(n) { if n < 2 { return n }; return fib(n - 1) + fib(n - 2) }
    print("fib: {fib(30)}\n")
    """

let found = run("""
    let x = 1
      print(x)
    """, trace: true)
```

- The text is taken as written. Nothing in it is an escape or a value: `\n` is two characters,
  `{name}` is braces around a name, a quote is a quote and a `#` starts no comment. So it holds
  another language's code, JSON or a pattern without a backslash added. Text that needs a value
  is a block joined to a one-line literal by `+`, or a one-line literal.
- The indentation of the closing quotes is cut from every line, and what a line is indented
  beyond it is text. No line is indented less, but for a blank one, and the closing quotes are
  indented deeper than the line their statement starts on.
- The lines are joined by line breaks, so the text has none after its last line: `Script` ends
  in `")`. An empty line before the closing quotes ends the text with a line break.
- No line of the text starts with `"""`, as that line would close the block.
- A block is a literal like any other: a constant, a default of a field or a parameter, an
  argument, one side of `+` or `==`.

A string literal in one pair of quotes ends on the line it starts on. Long text with escapes or
values in it is written as literals joined by `+`,
one a line, which are one literal: with no values in them it is plain text, so it can be a
constant, a field's default or a global's value, and takes no memory as the program runs.

```snail
const Usage = "usage: slate <command> [options]\n" +
    "  run <file>       run a script\n" +
    "  test             run the tests\n"
```

An interpolated string is also a value of its own, wherever a `str` or a `cstr` is wanted, and so
is `a + b` of two `str` that are not both literals, which is the interpolated text `"{a}{b}"`:

```snail
draw_text(16, 16, "score {score}")
let title = "Level {level}"
SDL_SetWindowTitle(window, "fps {fps:.0}")      # passes as a C string
```

Its text lasts until the end of the block that makes it: each pass of a loop's body is a block of
its own, and a lambda's body lasts until the lambda returns. The block releases the text at every
exit, so a loop that makes text on every pass reuses the same memory. Text made in the value of a
`return` is that return's to release, so a function whose last line is
`return fail("no such key '{key}'")` pays for the text on that path alone, however often its
other paths run. The checker rejects the uses
that would keep the text longer: pushing it onto a list, storing it in a struct or a field,
assigning it to a variable declared in an outer block, and making it in a loop's condition, a
default value or a global's value. A function that keeps a `str` it is given, in a global for
instance, must copy it, as with any `str` that views memory it does not own. Text that must last is
built in a `[..]u8` with `+=`. The text is formatted into per-thread scratch memory that Snail
reuses (4 KB that the thread owns, then blocks from `malloc`, freed again when the block that made
them ends), and it ends with a zero byte past its length, which is what lets it pass as a C string.

A function whose result is a `str` may return such text, and the text then lasts until the end of
the block that calls the function, as if that block had made it:

```snail
fn describe(t: Token) -> str
    return "'{t.text}' on line {t.line}"

fn show(n: *Node) -> str                # each call's text stays until the first caller's block ends
    if n == null: return "."
    return "({show(n.left)} {n.value} {show(n.right)})"

for t in tokens
    print(describe(t))                  # released at the end of each pass
```

- What is returned may be interpolated text, a `+` of two `str`, a local that holds either, or
  the text another such function returned, also as one side of `? :` or an arm of a `match`. A
  `@display` method and a `=>` body may give it too.
- A call of such a function is text of the calling block, under the rules above: it is printed,
  passed on, compared, joined, kept in a `let` of that block or returned in turn, and it is not
  pushed, stored in a field, assigned to a variable of an outer block, called in a loop's
  condition or used as a default or a global's value. The error names the function: `the text
  that 'describe' returns lasts until the end of the block that calls it`.
- The function cannot be a function value, as only a direct call tells the calling block to
  release the text, and a lambda cannot give such text as its result.
- Only a result of type `str` takes such text. Inside a tuple or as a `str?` it is an error, and
  a function whose text must outlast its caller's block returns a `[..]u8`.

Where a `[..]u8` is wanted, interpolated text, a `+` of two `str` or a plain literal is instead a
new list holding the text, which the program owns and frees: it may be returned, pushed, stored
in a field or kept anywhere.

```snail
fn label(n: int) -> [..]u8
    return "item {n}"           # a new list, for the caller to free

fn main()
    var names: [..][..]u8
    names.push(label(1))
    names.push("plain")
    print(str(names[0]), str(names[1]))
    for ref n in names: n.free()
    names.free()
```

`format(&buffer, "{fps:.0} fps")` writes the same text into a byte buffer (a `[N]u8` through a
pointer, or a `[]u8`) and returns it as a `str`. Text that does not fit is truncated, and the
buffer always ends with a zero byte, so `text.ptr as cstr` hands it to C.

A `[..]u8` list builds text of any length. `+=` appends a `str`, an interpolated string (formatted
straight into the list, as `print` would write it) or a byte, growing the list as `push` does, and
`str(list)` reads the list as text without copying:

```snail
var out: [..]u8
for i, row in ranks
    if i > 0: out += '/'
    out += "{row}"
out += " w {castling}"
print(str(out))
out.free()
```

The list owns its bytes, so nothing is allocated behind the program's back: `clear()` keeps the
buffer for reuse and `free()` releases it. A `str` taken from the list views its bytes and is
valid until the list next grows or is freed.

`read_line()` gives a `str?`, none at the end of input. The command line comes in through
`fn main(args: []str)` (see [Functions](#functions)); `arg_count()` and `arg(i)` read it too.

## SIMD vectors

Vector types are named `<lane type>x<lanes>`, such as `u16x16`, `i32x8` or `f32x4`. They map to
clang vector types, so the same source compiles to SSE, AVX2 or AVX-512, depending on the target:

```snail
let target = u16x16.splat(code)
let mask = (u16x16.load(codes + i) == target).bits    # one bit per matching lane
if mask: return i + mask.first
```

Supported: arithmetic and bitwise operators (vector with vector, or vector with scalar),
comparisons (giving lane masks), `.bits`, `.any`, `.all`, `.sum`, `.min`, `.max`,
`T.load(pointer)` and `v.store(pointer)`. Float math functions, `min`, `max`, `abs` and `clamp`
work lane by lane on float vectors.

`load` and `store` accept any address. `T.load_aligned(pointer)` and `v.store_aligned(pointer)`
require one aligned to the vector's size (16 bytes for an `f32x4`; `alloc` returns 64-byte
aligned memory) and compile to a single aligned access, which the GPU needs for its 128-bit
loads and stores; with an unknown alignment it reads 4 bytes or fewer at a time. A misaligned
address is undefined behavior in a release build and a panic naming the Snail line in a debug
build.

- Vectors of `f16` and `bf16` lanes (`f16x8`, `bf16x32`) compute each lane as the scalar does:
  in f32, rounded back once, so a lane has the bits of the same scalar operation. A scalar
  operand is converted to f32 (a constant takes the lane type first) and used in every lane.
  Comparisons give lanes of all ones, `&`, `|` and `^` combine two such vectors' bits, `.sum`
  adds the lanes in order in f32 and rounds once, and `-v` flips each sign bit. `as` converts
  between them and f32 vectors with SIMD integer operations, and to and from other vectors with
  equal lane counts lane by lane.

- `as` converts vectors. With equal lane counts it converts each lane (`bytes as i16x32` widens an
  `i8x32`); with equal total size it reinterprets the bits (`u8x32 as u32x8`).
- `(v as i32x32).sum` adds `i16` lanes without overflow. For `i16x8` through `i16x64` this is
  `pmaddwd` against ones, which widens and adds pairs in one instruction.
- `v.compress_store(pointer, mask)` writes the lanes whose bit is set in `mask` contiguously and
  in order, and returns how many were written. It may write up to a whole vector past them, so the
  destination needs that room. For 32-bit lanes it uses AVX-512 `vpcompressd`, AVX2 `vpermd` with a
  table, or SSSE3 `pshufb`, whichever the target has; other lane types use a loop.
- `dot4(acc, a, b)` adds to each `i32` lane of `acc` (an `i32x4`, `i32x8` or `i32x16`) the four
  products of the unsigned bytes of `a` and the signed bytes of `b` in that lane, exactly on
  every target: VNNI `vpdpbusd` where available, otherwise the bytes widened to 16 bits and
  `pmaddwd`. It is the core operation of quantized neural-network layers.
- `mul_high(a, b)` is the upper 64 bits of the 128-bit product of two `u64`, for example to map a
  hash onto a table of any size: `mul_high(hash, buckets)`.

## Threads and atomics

- `spawn(work, data)` runs `fn work(data: *T)` on a new thread and returns a handle for
  `join(handle)`.
- Every thread has a 16 MB stack, the main thread too (on Linux up to the system's hard limit,
  if that is lower). `stack_left()` gives the bytes the calling thread has left, so code that
  recurses on input it does not control, such as an interpreter or a parser, can stop with an
  error of its own: `if stack_left() < 64 * 1024: return too_deep()`. A frame's size differs
  between debug, release and checked builds, so a count of calls is no measure.
- `lock(&flag)` / `unlock(&flag)` is a spin lock on an `int`.
- `atomic_load`, `atomic_store`, `atomic_add`, `atomic_or`, `atomic_and`, `atomic_xor`,
  `atomic_min` and `atomic_max` are relaxed atomics; the read-modify-write forms return the
  previous value. `atomic_add` also adds floats.
- `atomic_swap(&x, v)` stores `v` and returns the previous value. `atomic_cas(&x, expected,
  desired)` stores `desired` only if `x` holds `expected` and reports whether it did; it works on
  integers, bools and pointers. Both are full barriers.
- `atomic_store_release(&x, v)` and `atomic_load_acquire(&x)` publish data between threads: once
  an acquire load reads the value a release store wrote, every write the storing thread made
  before the store is visible to the loading thread. `atomic_fence()` orders all of a thread's
  memory accesses around it.
- A struct field marked `@volatile` is re-read on every access, as needed for a flag that another
  thread sets, such as a stop flag.

## Attributes

| Attribute | Applies to | Effect |
|---|---|---|
| `@inline`, `@noinline` | functions | always or never inline |
| `@hot`, `@cold`, `@flatten` | functions | clang's attributes of the same names |
| `@nosave` | functions | the function saves no registers on entry; callers save what they need around the call (see below) |
| `@display` | methods | the method `print` and `format` use for the type |
| `@bits(T)` | distinct unsigned types | a set of bit positions of type `T` |
| `@ordinal` | distinct integer types | position arithmetic |
| `@align(n)` | fields, globals | alignment in bytes |
| `@volatile` | fields | re-read on every access |
| `@unroll` | `for` loops | unrolled fully when the trip count is known at compile time (see Loops) |
| `@hlsl("file.hlsli")` | structs, constants | shared with shaders (see [shaders.md](shaders.md)) |
| `@tune` | constants, globals | per-thread tunable values (see [Tune builds](#tune-builds)) |
| `@kernel` | functions | runs on NVIDIA GPUs (see [gpu.md](gpu.md)) |
| `@shared` | globals | GPU memory each block of a kernel launch has its own copy of (see [gpu.md](gpu.md)) |
| `@keep` | globals, structs | a running hot build's reset leaves the global, or every value of the struct a global or `main`'s variable holds, as it is, such as a library's open window (see [hot.md](hot.md)) |
| `@on_panic` | functions | runs once when the program panics, fails an assert or crashes, after the message and before it ends: the program's last words, such as saving the game or flushing a log; a free function taking and giving nothing, one per program. A panic inside it ends the program at once (see [tooling.md](tooling.md#crash-reports)) |
| `@on_reset` | functions | a running hot build's reset calls it first, to close what the program opened, such as a file or a database; a free function taking and giving nothing (see [hot.md](hot.md)) |
| `@when(cond)` | functions | a call runs, and its arguments are evaluated, only while `cond` holds, so `log_debug("{state}")` costs one test while debug lines are off; the function gives nothing, and `cond` reads globals and constants, not parameters |

Any other attribute name is an error, so a misspelled one does not go unnoticed, except on a
struct's field or an enum's member, where any other attribute is a tag for `fields(T)` or
`members(T)` to read (see [Fields of a type](#fields-of-a-type) and
[Members of an enum](#members-of-an-enum)).

`@nosave` uses clang's `preserve_none` calling convention. It targets deeply recursive functions
and the hot functions they call: on Windows every call otherwise saves and restores all eight
callee-saved registers, even in calls that return immediately. In a recursive search it measured
about 2% faster.

Global arrays of 64 bytes or more are cache-line aligned automatically.

## Built-in functions

[builtins.md](builtins.md) describes every built-in in detail: its arguments, result, and whether
it folds at compile time or runs in GPU code.

| Area | Functions |
|---|---|
| Math | `min max abs clamp`; on floats `sqrt sin cos tan asin acos atan atan2 sinh cosh tanh exp exp2 log log2 log10 pow floor ceil round trunc fma copysign hypot fmod erf rsqrt`, and `fast_exp fast_exp2 fast_log fast_log2 fast_sin fast_cos fast_tanh fast_rsqrt` (approximate on the GPU) |
| Bits | `x.count`, `x.first`, `x.last`, `x.many` (two or more bits), `x.any`, `x.none`, `x.pop()`, `x.swap_bytes`, `x.rotl(n)`, `x.rotr(n)` on unsigned integers; `pext(x, mask)`, `pdep(x, mask)`, `has_pext()`; `mul_high(a, b)` |
| Integer arithmetic | `wrapping_add wrapping_sub wrapping_mul` (wrap at the type's width), `checked_add checked_sub checked_mul` (the wrapped result and whether the exact result fit) |
| Floats | `x.bits` gives the IEEE bits as `u32`/`u64`; `f32.from_bits(n)` and `f64.from_bits(n)` read them back, NaN payloads included |
| Memory | `alloc[T](count)` (zeroed, 64-byte aligned), `free`, `alloc_large[T](count)` / `free_large(p)` / `large_pages()`, `copy(dst, src, count)`, `zero(pointer[, count])`, `prefetch(pointer)`, `sizeof(T)`, `alignof(T)`, `offsetof(T, field)` |
| Sorting | `list.sort()` and `list.sort(by)`, and the same on slices and arrays |
| Time and system | `now_ms()`, `now_ns()`, `cycles()`, `sleep_ms(n)`, `cpu_count()`, `pin(cpu_mask)`, `pin(cpus)` |
| Control | `assert`, `static_assert`, `panic`, `exit`, `unreachable`; the branch hints `likely(c)` and `unlikely(c)` |
| Build information | `build_date()` (`"2026-11-09"`), `version()` (the `version` in `snail.toml`, `""` otherwise), `cpu_variant()` (the running copy of a `--universal` build, `""` otherwise) |
| Files and shaders | `embed(path)`, `embed_dir(folder)`, `shader(path, ...)` (see [shaders.md](shaders.md)) |
| GPU | `gpu_code()`, `gpu_args(kernel, ...)`, `gpu_arch()`; in GPU code `thread_index block_index block_size grid_size lane_index sync_threads sync_warp thread_fence warp_shuffle warp_shuffle_xor warp_shuffle_down warp_shuffle_up warp_any warp_all warp_ballot shared_memory[T] warp_mma warp_load_matrix warp_load_matrix_transposed shared_copy_async shared_copy_commit shared_copy_wait` (see [gpu.md](gpu.md)) |

Notes:

- `pext` and `pdep` use BMI2 instructions when the target has them and a correct portable
  fallback otherwise; `has_pext()` reports which.
- `fmod` returns the remainder with the dividend's sign, like JavaScript's `%` on numbers. A call
  on `f32` stays in single precision (`sinf`), a call mixing `f32` and `f64` computes in `f64`,
  and calls with constant arguments fold at compile time: `const tau = 2.0 * acos(-1.0)`.
- `x.swap_bytes` reverses the byte order of a `u16`, `u32` or `u64` (`bswap`).
- `erf` is the error function and `rsqrt(x)` is `1 / sqrt(x)`. The `fast_` functions are the
  accurate ones on the CPU and the GPU's approximate instructions in GPU code.
- `alloc_large` allocates on 2 MB pages when the OS allows it, and falls back to ordinary pages
  otherwise; `large_pages()` reports which was used. On Windows large pages need the "Lock pages
  in memory" privilege, which the program enables for itself. On Linux the memory is 2 MB aligned
  and advised for transparent huge pages, and `large_pages()` is true when the kernel has them
  enabled; the kernel then backs the memory with huge pages where it can.

## Tune builds

`@tune` on a number constant or a global changes nothing in an ordinary build. In a tune build
(`--tune`, or `tune = true` in `snail.toml`, always a release build), every thread has its own copy
of each `@tune` constant, starting at its declared value and never folded, and its own copy of each
`@tune` global. `tune_count()`, `tune_name(i)`, `tune_default(i)`, `tune_integer(i)`,
`tune_get(i)` and `tune_set(i, value)` list and change the calling thread's copies, in declaration
order; integers round to the nearest value. `tune_count()` is 0 outside a tune build. This lets a
tuner run two configurations of a program against each other, each on its own threads:

```snail
@tune const Margin = 150
@tune var cache: [CacheSlots]u64        # each configuration keeps its own cache

for i in 0..tune_count()
    if tune_name(i) == "Margin": tune_set(i, 172)
```

In a tune build a `@tune` constant cannot size an array or be folded into another constant, and a
`@tune` global takes no initializer or a compile-time one: startup code, `init` blocks included,
runs on the main thread only.
