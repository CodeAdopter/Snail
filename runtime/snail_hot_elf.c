// Linux's half of loading a patch (runtime/snail_hot.c): the program's names from its own symbol
// table, read from /proc/self/exe, and a patch as an ELF relocatable object file, placed near the
// program's image with its relocations applied. snailc puts this file after runtime/snail_hot.c in
// a hot build's sn_hot.c.
//
// A name a patch needs from a shared library, such as the C library's or SDL's functions, is
// reached through a jump of its own within reach of the patch, and a global reached through the
// global offset table gets a slot of its own beside the patch's code.

#ifdef __linux__

// Reads the whole of a file into memory, which stays, since the names in its string tables are
// kept. Returns 0 if the file cannot be read.
static unsigned char *sn_hot_read_whole(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char *data = 0;
    size_t used = 0, cap = 0;
    for (;;)
    {
        if (used == cap)
        {
            cap = cap ? cap * 2 : 1 << 20;
            data = (unsigned char *)realloc(data, cap);
        }
        size_t got = fread(data + used, 1, cap - used, f);
        used += got;
        if (got == 0) break;
    }
    fclose(f);
    *size = used;
    return data;
}

// Returns the section headers of an ELF file of `size` bytes, or 0 if it is not a 64-bit x86-64 one
// of that kind.
static const Elf64_Shdr *sn_hot_sections(const unsigned char *data, size_t size, int kind, int *count)
{
    if (size < sizeof(Elf64_Ehdr)) return 0;
    const Elf64_Ehdr *e = (const Elf64_Ehdr *)data;
    if (memcmp(e->e_ident, ELFMAG, SELFMAG) != 0 || e->e_ident[EI_CLASS] != ELFCLASS64 || e->e_machine != EM_X86_64)
        return 0;
    if (kind && e->e_type != kind) return 0;
    if (e->e_shoff + (size_t)e->e_shnum * sizeof(Elf64_Shdr) > size) return 0;
    *count = e->e_shnum;
    return (const Elf64_Shdr *)(data + e->e_shoff);
}

// Reads the program's own names: every function and global its symbol table holds, statics too, at
// the addresses it was loaded at.
static int sn_hot_read_names(char *error, size_t error_size)
{
    size_t size = 0;
    unsigned char *data = sn_hot_read_whole("/proc/self/exe", &size);
    int count = 0;
    const Elf64_Shdr *sections = data ? sn_hot_sections(data, size, 0, &count) : 0;
    if (!sections) { snprintf(error, error_size, "cannot read the program's own file"); return 0; }
    uintptr_t at, end;
    sn_hot_image(&at, &end);
    uintptr_t bias = ((const Elf64_Ehdr *)data)->e_type == ET_DYN ? sn_hot_image_bias : 0;
    int found = 0;
    for (int i = 0; i < count; i++)
    {
        if (sections[i].sh_type != SHT_SYMTAB) continue;
        const Elf64_Sym *symbols = (const Elf64_Sym *)(data + sections[i].sh_offset);
        size_t n = sections[i].sh_size / sizeof(Elf64_Sym);
        const char *strings = (const char *)(data + sections[sections[i].sh_link].sh_offset);
        for (size_t k = 0; k < n; k++)
        {
            const Elf64_Sym *s = &symbols[k];
            int type = ELF64_ST_TYPE(s->st_info);
            if (s->st_shndx == SHN_UNDEF || s->st_name == 0 || (type != STT_FUNC && type != STT_OBJECT)) continue;
            const char *name = strings + s->st_name;
            sn_hot_put(name, strlen(name), (void *)(bias + s->st_value));
            found = 1;
        }
    }
    if (!found)
    {
        snprintf(error, error_size, "the program has no symbol table; a hot build must not be stripped");
        return 0;
    }
    return 1;
}

static int sn_hot_place_object(const char *path, sn_hot_object *o, char *error, size_t error_size)
{
    size_t size = 0;
    unsigned char *data = sn_hot_read_whole(path, &size);
    if (!data) { snprintf(error, error_size, "cannot read %s", path); return 0; }
    int count = 0;
    const Elf64_Shdr *sections = sn_hot_sections(data, size, ET_REL, &count);
    if (!sections)
    {
        snprintf(error, error_size, "%s is not an x86-64 object file", path);
        return 0;
    }

    // Where each section that takes memory goes, or -1 for one left out.
    size_t *place = (size_t *)calloc((size_t)count + 1, sizeof(size_t));
    size_t total = 0;
    int symbol_section = -1;
    for (int i = 0; i < count; i++)
    {
        const Elf64_Shdr *s = &sections[i];
        place[i] = (size_t)-1;
        if (s->sh_type == SHT_SYMTAB) symbol_section = i;
        if (!(s->sh_flags & SHF_ALLOC) || s->sh_size == 0) continue;
        if (s->sh_flags & SHF_TLS)
        {
            snprintf(error, error_size, "%s holds thread-local storage, which a patch cannot add", path);
            return 0;
        }
        size_t align = s->sh_addralign > 1 ? (size_t)s->sh_addralign : 1;
        total = (total + align - 1) & ~(align - 1);
        place[i] = total;
        total += s->sh_size;
    }
    if (symbol_section < 0) { snprintf(error, error_size, "%s has no symbol table", path); return 0; }
    const Elf64_Sym *symbols = (const Elf64_Sym *)(data + sections[symbol_section].sh_offset);
    size_t symbol_count = sections[symbol_section].sh_size / sizeof(Elf64_Sym);
    const char *strings = (const char *)(data + sections[sections[symbol_section].sh_link].sh_offset);

    // Room for a jump and an offset table slot per name the object needs from outside it.
    total = (total + 15) & ~(size_t)15;
    size_t far_at = total;
    total += symbol_count * 32;
    unsigned char *base = sn_hot_near(total);
    if (!base) { snprintf(error, error_size, "no memory near the program for %s", path); return 0; }
    size_t far_used = far_at;
    for (int i = 0; i < count; i++)
        if (place[i] != (size_t)-1 && sections[i].sh_type != SHT_NOBITS)
            memcpy(base + place[i], data + sections[i].sh_offset, sections[i].sh_size);

    // Each symbol's address, and for one from outside the program, a jump to it and a slot holding
    // it, made when a relocation needs them.
    uint64_t *address = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    unsigned char *outside = (unsigned char *)calloc(symbol_count + 1, 1);
    uint64_t *jump_at = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    uint64_t *slot_at = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    for (size_t i = 1; i < symbol_count; i++)
    {
        const Elf64_Sym *s = &symbols[i];
        int type = ELF64_ST_TYPE(s->st_info);
        int bind = ELF64_ST_BIND(s->st_info);
        const char *name = strings + s->st_name;
        if (s->st_shndx == SHN_ABS) { address[i] = s->st_value; continue; }
        if (s->st_shndx == SHN_COMMON)
        {
            snprintf(error, error_size, "%s has a common symbol %s; compile it with -fno-common", path, name);
            return 0;
        }
        if (s->st_shndx != SHN_UNDEF)
        {
            if (s->st_shndx >= count || place[s->st_shndx] == (size_t)-1) continue;
            unsigned char *own = base + place[s->st_shndx] + s->st_value;
            // a global the program or an earlier patch defines already is that one
            if (bind != STB_LOCAL && type == STT_OBJECT)
            {
                void *at = sn_hot_existing_global(o, name, own);
                if (at)
                {
                    address[i] = (uint64_t)(uintptr_t)at;
                    continue;
                }
            }
            address[i] = (uint64_t)(uintptr_t)own;
            continue;
        }
        if (s->st_name == 0) continue;
        void *at = sn_hot_find(name, strlen(name));
        if (!at)
        {
            at = sn_hot_library_symbol(name);
            if (at) outside[i] = 1;
        }
        if (!at && bind != STB_WEAK)
        {
            snprintf(error, error_size, "the program has no '%s' for %s", name, path);
            return 0;
        }
        address[i] = (uint64_t)(uintptr_t)at;
    }

    // Relocations, whose addends are in the entries.
    for (int i = 0; i < count; i++)
    {
        const Elf64_Shdr *rs = &sections[i];
        if (rs->sh_type != SHT_RELA || rs->sh_info >= (uint32_t)count || place[rs->sh_info] == (size_t)-1) continue;
        const Elf64_Rela *r = (const Elf64_Rela *)(data + rs->sh_offset);
        size_t n = rs->sh_size / sizeof(Elf64_Rela);
        for (size_t k = 0; k < n; k++)
        {
            unsigned char *at = base + place[rs->sh_info] + r[k].r_offset;
            uint32_t symbol = (uint32_t)ELF64_R_SYM(r[k].r_info);
            uint32_t type = (uint32_t)ELF64_R_TYPE(r[k].r_info);
            int64_t addend = r[k].r_addend;
            uint64_t target = symbol < symbol_count ? address[symbol] : 0;
            if (type == R_X86_64_NONE) continue;
            if (!target && symbol && ELF64_ST_TYPE(symbols[symbol].st_info) == STT_SECTION)
            {
                snprintf(error, error_size, "%s refers to a section a patch leaves out", path);
                return 0;
            }
            switch (type)
            {
            case R_X86_64_64:
            {
                uint64_t v = target + (uint64_t)addend;
                memcpy(at, &v, 8);
                break;
            }
            case R_X86_64_PC64:
            {
                int64_t v = (int64_t)target + addend - (int64_t)(uintptr_t)at;
                memcpy(at, &v, 8);
                break;
            }
            case R_X86_64_PC32:
            case R_X86_64_PLT32:
            {
                int64_t v = (int64_t)target + addend - (int64_t)(uintptr_t)at;
                if (v != (int32_t)v && outside[symbol])
                {
                    // a library's function, called through a jump within reach
                    if (!jump_at[symbol])
                    {
                        unsigned char jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 };
                        memcpy(jump + 6, &target, 8);
                        memcpy(base + far_used, jump, 14);
                        jump_at[symbol] = (uint64_t)(uintptr_t)(base + far_used);
                        far_used += 16;
                    }
                    v = (int64_t)jump_at[symbol] + addend - (int64_t)(uintptr_t)at;
                }
                if (v != (int32_t)v)
                {
                    snprintf(error, error_size, "%s cannot reach '%s' from where it was placed", path,
                        strings + symbols[symbol].st_name);
                    return 0;
                }
                int32_t w = (int32_t)v;
                memcpy(at, &w, 4);
                break;
            }
            case R_X86_64_GOTPCREL:
            case R_X86_64_GOTPCRELX:
            case R_X86_64_REX_GOTPCRELX:
            {
                // the address, in a slot of the patch's own
                if (!slot_at[symbol])
                {
                    memcpy(base + far_used, &target, 8);
                    slot_at[symbol] = (uint64_t)(uintptr_t)(base + far_used);
                    far_used += 16;
                }
                int64_t v = (int64_t)slot_at[symbol] + addend - (int64_t)(uintptr_t)at;
                if (v != (int32_t)v)
                {
                    snprintf(error, error_size, "%s cannot reach a slot from where it was placed", path);
                    return 0;
                }
                int32_t w = (int32_t)v;
                memcpy(at, &w, 4);
                break;
            }
            case R_X86_64_32:
            case R_X86_64_32S:
            {
                int64_t v = (int64_t)target + addend;
                if (type == R_X86_64_32 ? (v < 0 || v > 0xFFFFFFFFll) : v != (int32_t)v)
                {
                    snprintf(error, error_size, "%s needs an address that does not fit 32 bits; compile it with -fPIE",
                        path);
                    return 0;
                }
                uint32_t w = (uint32_t)v;
                memcpy(at, &w, 4);
                break;
            }
            default:
                snprintf(error, error_size, "%s has a relocation of type %u, which a patch cannot hold", path, type);
                return 0;
            }
        }
    }
    sn_hot_flush_code(base, total);

    // What it defines: its functions and globals in the sections it placed.
    for (size_t i = 1; i < symbol_count; i++)
    {
        const Elf64_Sym *s = &symbols[i];
        int type = ELF64_ST_TYPE(s->st_info);
        if (!address[i] || s->st_name == 0 || s->st_shndx == SHN_UNDEF || s->st_shndx == SHN_ABS) continue;
        if (type != STT_FUNC && type != STT_OBJECT && type != STT_NOTYPE) continue;
        sn_hot_add_defined(o, strings + s->st_name, (void *)(uintptr_t)address[i], type == STT_FUNC,
            ELF64_ST_BIND(s->st_info) != STB_LOCAL);
    }
    free(place);
    free(address);
    free(outside);
    free(jump_at);
    free(slot_at);
    o->base = base;
    o->size = total;
    return 1;
}

#endif
