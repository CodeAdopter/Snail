// Growable lists. snailc appends this file after snail.h, whose `sn_alloc`, `sn_free` and
// `sn_check` it uses, only when the program uses a list type.
//
// A list is a `struct { T *ptr; i64 len; i64 cap; }` that the emitter declares for each element
// type. The operations are C statement-expression macros because they are generic over the
// element type. Through `__typeof__` and `__auto_type`, one definition serves every list type with
// no per-type code from snailc, and each macro argument is evaluated exactly once.

// Grows the buffer to hold at least `need` items. Capacity doubles (minimum 8), so a sequence of
// pushes costs amortized constant time. It allocates, copies and frees instead of calling
// `realloc`, because `sn_alloc` memory is 64-byte aligned and zeroed and `realloc` preserves
// neither. The new slots therefore start zeroed.
static __attribute__((unused)) void sn_list_grow(void **ptr, i64 *cap, i64 size, i64 need)
{
    i64 c = *cap < 8 ? 8 : *cap * 2;
    if (c < need) c = need;
    void *p = sn_alloc((u64)(c * size));
    if (*ptr)
    {
        memcpy(p, *ptr, (size_t)(*cap * size));
        sn_free(*ptr);
    }
    *ptr = p;
    *cap = c;
}

// Appends the bytes of `s` to a `[..]u8`, for `text += piece`. `s` may view this list's own bytes,
// which growing moves, so its offset is kept across the growth and the copy may overlap.
static __attribute__((unused)) void sn_text_append(u8 **ptr, i64 *len, i64 *cap, str s)
{
    if (s.len <= 0) return;
    if (*len + s.len > *cap)
    {
        bool own = *ptr && s.ptr >= *ptr && s.ptr < *ptr + *len;
        i64 at = own ? (i64)(s.ptr - *ptr) : 0;
        sn_list_grow((void **)ptr, cap, 1, *len + s.len);
        if (own) s.ptr = *ptr + at;
    }
    memmove(*ptr + *len, s.ptr, (size_t)s.len);
    *len += s.len;
}

// Appends to a `[..]u8` what `print` would write, for `text += "...{x}..."`. It formats into the
// spare capacity first. If that is too small, it grows to fit and formats again. `sn_vformat`
// writes a zero byte after the text, inside the capacity but past the length.
static __attribute__((unused)) void sn_text_appendf(u8 **ptr, i64 *len, i64 *cap, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    i64 room = *cap - *len;
    int n = sn_vformat(room > 0 ? (char *)*ptr + *len : NULL, room > 0 ? (size_t)room : 0, format, args);
    va_end(args);
    if (n < 0) return;
    if ((i64)n >= room)
    {
        sn_list_grow((void **)ptr, cap, 1, *len + n + 1);
        va_start(args, format);
        sn_vformat((char *)*ptr + *len, (size_t)n + 1, format, args);
        va_end(args);
    }
    *len += n;
}

// Panics for `pop()` on an empty list. Never returns.
static __attribute__((unused)) i64 sn_list_empty(void)
{
    fflush(stdout);
    fprintf(stderr, "panic: pop from an empty list\n");
    SN_PANICKED();
    exit(1);
}

// Appends `v`. The value is evaluated into a temporary before the list grows, so pushing an item
// of the same list (`l.push(l[0])`) never reads the freed buffer.
#define sn_list_push(l, v) ({ __auto_type sn_l_ = (l); __typeof__(*sn_l_->ptr) sn_v_ = (v); if (sn_l_->len == sn_l_->cap) sn_list_grow((void **)&sn_l_->ptr, &sn_l_->cap, (i64)sizeof(*sn_l_->ptr), sn_l_->len + 1); sn_l_->ptr[sn_l_->len++] = sn_v_; (void)0; })

// Appends a zeroed item and yields a pointer to it, valid until the list next grows.
#define sn_list_add(l) ({ __auto_type sn_l_ = (l); if (sn_l_->len == sn_l_->cap) sn_list_grow((void **)&sn_l_->ptr, &sn_l_->cap, (i64)sizeof(*sn_l_->ptr), sn_l_->len + 1); memset(&sn_l_->ptr[sn_l_->len], 0, sizeof(*sn_l_->ptr)); &sn_l_->ptr[sn_l_->len++]; })

// Removes and yields the last item. Panics if the list is empty.
#define sn_list_pop(l) ({ __auto_type sn_l_ = (l); if (sn_l_->len <= 0) sn_list_empty(); sn_l_->ptr[--sn_l_->len]; })

// Puts `v` at index `i`, which is 0 to the length, and moves the items from there on up by one.
// The index is checked in every build, after `v` is evaluated, which may change the list. The
// value is held in a temporary before the list grows, so inserting an item of the same list
// (`l.insert(0, l[2])`) never reads the freed buffer.
#define sn_list_insert(l, i, v) ({ __auto_type sn_l_ = (l); i64 sn_ix_ = (i64)(i); __typeof__(*sn_l_->ptr) sn_v_ = (v); i64 sn_at_ = sn_check(sn_ix_, sn_l_->len + 1); if (sn_l_->len == sn_l_->cap) sn_list_grow((void **)&sn_l_->ptr, &sn_l_->cap, (i64)sizeof(*sn_l_->ptr), sn_l_->len + 1); memmove(&sn_l_->ptr[sn_at_ + 1], &sn_l_->ptr[sn_at_], (size_t)(sn_l_->len - sn_at_) * sizeof(*sn_l_->ptr)); sn_l_->ptr[sn_at_] = sn_v_; sn_l_->len++; (void)0; })

// Removes item `i`, shifting the later items down, and yields it. The index is checked in every
// build.
#define sn_list_remove(l, i) ({ __auto_type sn_l_ = (l); i64 sn_at_ = sn_check((i), sn_l_->len); __typeof__(*sn_l_->ptr) sn_r_ = sn_l_->ptr[sn_at_]; memmove(&sn_l_->ptr[sn_at_], &sn_l_->ptr[sn_at_ + 1], (size_t)(sn_l_->len - sn_at_ - 1) * sizeof(*sn_l_->ptr)); sn_l_->len--; sn_r_; })

// Removes item `i` by moving the last item into its place, and yields it. This takes constant
// time, but the order of the items changes. The index is checked in every build.
#define sn_list_swap_remove(l, i) ({ __auto_type sn_l_ = (l); i64 sn_at_ = sn_check((i), sn_l_->len); __typeof__(*sn_l_->ptr) sn_r_ = sn_l_->ptr[sn_at_]; sn_l_->ptr[sn_at_] = sn_l_->ptr[sn_l_->len - 1]; sn_l_->len--; sn_r_; })

// Ensures capacity for `n` items without changing the length.
#define sn_list_reserve(l, n) ({ __auto_type sn_l_ = (l); i64 sn_need_ = (i64)(n); if (sn_need_ > sn_l_->cap) sn_list_grow((void **)&sn_l_->ptr, &sn_l_->cap, (i64)sizeof(*sn_l_->ptr), sn_need_); (void)0; })

// Sets the length to `n` (a negative `n` counts as 0). Items past the old length are zeroed
// explicitly even without reallocation, since shrinking leaves stale values in the buffer.
#define sn_list_resize(l, n) ({ __auto_type sn_l_ = (l); i64 sn_want_ = (i64)(n); if (sn_want_ < 0) sn_want_ = 0; if (sn_want_ > sn_l_->cap) sn_list_grow((void **)&sn_l_->ptr, &sn_l_->cap, (i64)sizeof(*sn_l_->ptr), sn_want_); if (sn_want_ > sn_l_->len) memset(&sn_l_->ptr[sn_l_->len], 0, (size_t)(sn_want_ - sn_l_->len) * sizeof(*sn_l_->ptr)); sn_l_->len = sn_want_; (void)0; })

// `clear` keeps the buffer for reuse. `free` releases it and leaves an empty, reusable list.
#define sn_list_clear(l) ((void)((l)->len = 0))
#define sn_list_free(l) ({ __auto_type sn_l_ = (l); sn_free(sn_l_->ptr); sn_l_->ptr = 0; sn_l_->len = 0; sn_l_->cap = 0; (void)0; })
