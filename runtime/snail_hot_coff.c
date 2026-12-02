// Windows' half of loading a patch (runtime/snail_hot.c): the program's names from the map the
// link wrote beside the executable, and a patch as a COFF object file, placed near the program's
// image with its relocations applied and its unwind tables registered. snailc puts this file after
// runtime/snail_hot.c in a hot build's sn_hot.c.

#ifdef _WIN32

// Reads the link's map of the program, whose lines name a symbol and its address at the preferred
// load address: " 0001:00000020       snl_main                   0000000140001020     sn_f00.obj".
static int sn_hot_read_names(char *error, size_t error_size)
{
    char path[MAX_PATH];
    DWORD length = GetModuleFileNameA(0, path, MAX_PATH - 4);
    if (length < 4) { snprintf(error, error_size, "cannot find the program's own file"); return 0; }
    memcpy(path + length - 4, ".map", 5);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(error, error_size, "cannot read the program's map %s", path); return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = (char *)malloc((size_t)size + 1);
    size_t got = fread(text, 1, (size_t)size, f);
    fclose(f);
    text[got] = 0;
    const char *preferred_line = strstr(text, "Preferred load address is ");
    if (!preferred_line) { snprintf(error, error_size, "%s is not a map lld wrote", path); return 0; }
    uint64_t preferred = strtoull(preferred_line + 26, 0, 16);
    uint64_t actual = (uint64_t)(uintptr_t)GetModuleHandleA(0);
    char *p = text;
    while (*p)
    {
        char *line = p;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        // section:offset, then the name, then the address
        char *q = line;
        while (*q == ' ') q++;
        if (!(q[4] == ':' && q[0] >= '0' && q[0] <= '9')) continue;
        if (strncmp(q, "0000:", 5) == 0) continue;
        q += 13;
        while (*q == ' ') q++;
        char *name = q;
        while (*q && *q != ' ') q++;
        size_t n = (size_t)(q - name);
        while (*q == ' ') q++;
        if (n == 0 || !*q) continue;
        // string literals and labels are never another file's to name
        if (name[0] == '?' || name[0] == '$' || name[0] == '.') continue;
        uint64_t at = strtoull(q, 0, 16);
        name[n] = 0;
        sn_hot_put(name, n, (void *)(uintptr_t)(at - preferred + actual));
    }
    return 1;
}

static uint16_t sn_hot_u16(const unsigned char *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t sn_hot_u32(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// Returns a symbol's or section's name, which is 8 bytes or a string table offset.
static const char *sn_hot_symbol_name(const unsigned char *s, const char *strings, char short_name[9])
{
    if (sn_hot_u32(s) == 0) return strings + sn_hot_u32(s + 4);
    memcpy(short_name, s, 8);
    short_name[8] = 0;
    return short_name;
}

static const char *sn_hot_section_name(const unsigned char *s, const char *strings, char short_name[9])
{
    memcpy(short_name, s, 8);
    short_name[8] = 0;
    if (short_name[0] == '/') return strings + atoi(short_name + 1);
    return short_name;
}

static int sn_hot_place_object(const char *path, sn_hot_object *o, char *error, size_t error_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(error, error_size, "cannot read %s", path); return 0; }
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    // The file stays in memory: the names in its string table are kept.
    unsigned char *data = (unsigned char *)malloc((size_t)file_size);
    size_t got = fread(data, 1, (size_t)file_size, f);
    fclose(f);
    if (got != (size_t)file_size || file_size < 20 || sn_hot_u16(data) != 0x8664)
    {
        snprintf(error, error_size, "%s is not an x86-64 object file", path);
        return 0;
    }
    int section_count = sn_hot_u16(data + 2);
    uint32_t symbol_at = sn_hot_u32(data + 8);
    uint32_t symbol_count = sn_hot_u32(data + 12);
    const unsigned char *sections = data + 20 + sn_hot_u16(data + 16);
    const unsigned char *symbols = data + symbol_at;
    const char *strings = (const char *)(symbols + (size_t)symbol_count * 18);
    char short_name[9];

    // Where each section goes, or -1 for one left out.
    size_t *place = (size_t *)calloc((size_t)section_count + 1, sizeof(size_t));
    size_t total = 0;
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        const char *name = sn_hot_section_name(s, strings, short_name);
        uint32_t flags = sn_hot_u32(s + 36);
        place[i] = (size_t)-1;
        if (flags & 0xA00) continue;   // linker directives, removed sections
        if (sn_hot_starts(name, ".debug") || sn_hot_starts(name, ".llvm")) continue;
        if (sn_hot_starts(name, ".tls"))
        {
            snprintf(error, error_size, "%s holds thread-local storage, which a patch cannot add", path);
            return 0;
        }
        uint32_t align_bits = (flags >> 20) & 0xF;
        size_t align = align_bits ? (size_t)1 << (align_bits - 1) : 16;
        total = (total + align - 1) & ~(align - 1);
        place[i] = total;
        total += sn_hot_u32(s + 16);
    }
    // Room for a jump or an address per name the object needs from outside it.
    total = (total + 15) & ~(size_t)15;
    size_t far_at = total;
    total += (size_t)symbol_count * 16;
    unsigned char *base = sn_hot_near(total);
    if (!base) { snprintf(error, error_size, "no memory near the program for %s", path); return 0; }
    size_t far_used = far_at;
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        uint32_t raw = sn_hot_u32(s + 20);
        if (place[i] != (size_t)-1 && raw && !(sn_hot_u32(s + 36) & 0x80))
            memcpy(base + place[i], data + raw, sn_hot_u32(s + 16));
    }

    // Each symbol's address, 0 for one in a section left out.
    uint64_t *address = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        int16_t section = (int16_t)sn_hot_u16(s + 12);
        uint8_t storage = s[16];
        if (section > 0)
        {
            if (place[section - 1] == (size_t)-1) continue;
            // a global the program or an earlier patch defines already is that one
            if (storage == 2 && !(sn_hot_u32(sections + (section - 1) * 40 + 36) & 0x20))
            {
                const char *name = sn_hot_symbol_name(s, strings, short_name);
                void *at = sn_hot_existing_global(o, name, base + place[section - 1] + sn_hot_u32(s + 8));
                if (at)
                {
                    address[i] = (uint64_t)(uintptr_t)at;
                    continue;
                }
            }
            address[i] = (uint64_t)(uintptr_t)(base + place[section - 1] + sn_hot_u32(s + 8));
            continue;
        }
        if (section == -1) { address[i] = sn_hot_u32(s + 8); continue; }
        if (section != 0 || (storage != 2 && storage != 105)) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        size_t n = strlen(name);
        void *at = sn_hot_find(name, n);
        if (!at && sn_hot_starts(name, "__imp_"))
        {
            // an import's address, kept in a slot of its own
            void *target = sn_hot_library_symbol(name + 6);
            if (target)
            {
                memcpy(base + far_used, &target, 8);
                at = base + far_used;
                far_used += 16;
            }
        }
        else if (!at)
        {
            // a DLL's function, reached through a jump within reach
            void *target = sn_hot_library_symbol(name);
            if (target)
            {
                unsigned char jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 };
                memcpy(jump + 6, &target, 8);
                memcpy(base + far_used, jump, 14);
                at = base + far_used;
                far_used += 16;
            }
        }
        if (!at && storage == 105 && s[17] > 0)
        {
            // a weak name with nothing to define it takes its default, resolved below
            address[i] = (uint64_t)-1;
            continue;
        }
        if (!at)
        {
            snprintf(error, error_size, "the program has no '%s' for %s", name, path);
            return 0;
        }
        address[i] = (uint64_t)(uintptr_t)at;
    }
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
        if (address[i] == (uint64_t)-1) address[i] = address[sn_hot_u32(symbols + (size_t)(i + 1) * 18)];

    // Relocations, whose addends are already in place.
    for (int i = 0; i < section_count; i++)
    {
        if (place[i] == (size_t)-1) continue;
        const unsigned char *s = sections + i * 40;
        const unsigned char *r = data + sn_hot_u32(s + 24);
        int count = sn_hot_u16(s + 32);
        if (sn_hot_u32(s + 36) & 0x01000000)
        {
            snprintf(error, error_size, "%s has a section with too many relocations", path);
            return 0;
        }
        for (int k = 0; k < count; k++, r += 10)
        {
            unsigned char *at = base + place[i] + sn_hot_u32(r);
            uint32_t symbol = sn_hot_u32(r + 4);
            uint16_t type = sn_hot_u16(r + 8);
            uint64_t target = address[symbol];
            if (!target)
            {
                snprintf(error, error_size, "%s refers to a section a patch leaves out", path);
                return 0;
            }
            if (type == 1)
            {
                uint64_t v;
                memcpy(&v, at, 8);
                v += target;
                memcpy(at, &v, 8);
            }
            else if (type == 3)
            {
                // an offset from the base, as the unwind tables registered below hold
                int64_t offset = (int64_t)(target - (uint64_t)(uintptr_t)base);
                if (offset < 0 || offset > 0xFFFFFFFFll)
                {
                    snprintf(error, error_size, "%s has unwind data that leaves the patch", path);
                    return 0;
                }
                uint32_t v = sn_hot_u32(at) + (uint32_t)offset;
                memcpy(at, &v, 4);
            }
            else if (type >= 4 && type <= 9)
            {
                int64_t delta = (int64_t)target - (int64_t)(uintptr_t)(at + 4 + (type - 4));
                int32_t v;
                memcpy(&v, at, 4);
                delta += v;
                if (delta != (int32_t)delta)
                {
                    snprintf(error, error_size, "%s cannot reach a name from where it was placed", path);
                    return 0;
                }
                v = (int32_t)delta;
                memcpy(at, &v, 4);
            }
            else
            {
                snprintf(error, error_size, "%s has a relocation of type %u, which a patch cannot hold", path, type);
                return 0;
            }
        }
    }
    // The unwind tables, for stack traces and for a jump out of a frame through the new code.
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        if (place[i] != (size_t)-1 && strcmp(sn_hot_section_name(s, strings, short_name), ".pdata") == 0)
            RtlAddFunctionTable((PRUNTIME_FUNCTION)(base + place[i]), sn_hot_u32(s + 16) / 12, (DWORD64)(uintptr_t)base);
    }
    FlushInstructionCache(GetCurrentProcess(), base, total);

    // What it defines: external and static symbols in the sections it placed.
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        if ((int16_t)sn_hot_u16(s + 12) <= 0 || !address[i] || (s[16] != 2 && s[16] != 3)) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        if (name == short_name) name = sn_hot_strdup(name);
        sn_hot_add_defined(o, name, (void *)(uintptr_t)address[i], sn_hot_u16(s + 14) == 0x20, s[16] == 2);
    }
    free(place);
    free(address);
    o->base = base;
    o->size = total;
    return 1;
}

#endif
