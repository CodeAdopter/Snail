// `sort()` for lists, slices and arrays. snailc appends this file after snail.h, whose `sn_alloc`
// and `sn_free` it uses, only when the program sorts.
//
// `sn_sort` is a macro rather than a function because it is generic over the item type, and so
// that clang sees the comparison where it is used and can inline it.

// Returns true if `a` sorts before `b`. It compares bytes, so UTF-8 text sorts by code point, and
// a prefix sorts first.
static bool sn_str_before(str a, str b)
{
    size_t n = (size_t)(a.len < b.len ? a.len : b.len);
    int c = n ? memcmp(a.ptr, b.ptr, n) : 0;
    return c < 0 || (c == 0 && a.len < b.len);
}

// Sorts the `N` items at `P`, keeping equal items in order. `BEFORE` is an expression in `sn_x_`
// and `sn_y_`, two items, that is true if `sn_x_` must come before `sn_y_`. An item moves ahead of
// another only when `BEFORE` holds, which keeps the sort stable. Runs of up to 16 items are
// insertion sorted in place. Longer arrays then merge the runs bottom-up through a buffer from
// `sn_alloc`.
#define sn_sort(P, N, BEFORE) ({ \
    __typeof__(&(P)[0]) sn_sp_ = (P); \
    i64 sn_sn_ = (i64)(N); \
    __typeof__(*sn_sp_) sn_x_, sn_y_; \
    for (i64 sn_lo_ = 0; sn_lo_ < sn_sn_; sn_lo_ += 16) \
    { \
        i64 sn_end_ = sn_lo_ + 16 < sn_sn_ ? sn_lo_ + 16 : sn_sn_; \
        for (i64 sn_i_ = sn_lo_ + 1; sn_i_ < sn_end_; sn_i_++) \
        { \
            __typeof__(*sn_sp_) sn_v_ = sn_sp_[sn_i_]; \
            i64 sn_j_ = sn_i_; \
            while (sn_j_ > sn_lo_) \
            { \
                sn_x_ = sn_v_; \
                sn_y_ = sn_sp_[sn_j_ - 1]; \
                if (!(BEFORE)) break; \
                sn_sp_[sn_j_] = sn_sp_[sn_j_ - 1]; \
                sn_j_--; \
            } \
            sn_sp_[sn_j_] = sn_v_; \
        } \
    } \
    if (sn_sn_ > 16) \
    { \
        __typeof__(sn_sp_) sn_from_ = sn_sp_; \
        __typeof__(sn_sp_) sn_to_ = sn_alloc((u64)sn_sn_ * sizeof(*sn_sp_)); \
        __typeof__(sn_sp_) sn_buf_ = sn_to_; \
        for (i64 sn_w_ = 16; sn_w_ < sn_sn_; sn_w_ *= 2) \
        { \
            for (i64 sn_lo_ = 0; sn_lo_ < sn_sn_; sn_lo_ += 2 * sn_w_) \
            { \
                i64 sn_mid_ = sn_lo_ + sn_w_ < sn_sn_ ? sn_lo_ + sn_w_ : sn_sn_; \
                i64 sn_hi_ = sn_lo_ + 2 * sn_w_ < sn_sn_ ? sn_lo_ + 2 * sn_w_ : sn_sn_; \
                i64 sn_i_ = sn_lo_, sn_j_ = sn_mid_, sn_k_ = sn_lo_; \
                while (sn_i_ < sn_mid_ && sn_j_ < sn_hi_) \
                { \
                    sn_x_ = sn_from_[sn_j_]; \
                    sn_y_ = sn_from_[sn_i_]; \
                    sn_to_[sn_k_++] = (BEFORE) ? sn_from_[sn_j_++] : sn_from_[sn_i_++]; \
                } \
                while (sn_i_ < sn_mid_) sn_to_[sn_k_++] = sn_from_[sn_i_++]; \
                while (sn_j_ < sn_hi_) sn_to_[sn_k_++] = sn_from_[sn_j_++]; \
            } \
            __typeof__(sn_sp_) sn_swap_ = sn_from_; \
            sn_from_ = sn_to_; \
            sn_to_ = sn_swap_; \
        } \
        if (sn_from_ != sn_sp_) memcpy(sn_sp_, sn_from_, (size_t)sn_sn_ * sizeof(*sn_sp_)); \
        sn_free(sn_buf_); \
    } \
    (void)0; })
