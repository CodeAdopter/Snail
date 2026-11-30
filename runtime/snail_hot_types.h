// What a hot build's data looks like (compiler/src/emit/hot_types.snail), for the runtime that
// moves values to a new layout when a struct's fields change (runtime/snail_hot_move.c). Both the
// program's shared header and the hot runtime, a C file of its own, start with this text.

#ifndef SN_HOT_TYPES
#define SN_HOT_TYPES

// The kinds of type, as emit/hot_types.snail numbers them.
enum
{
    SN_HOT_BYTES,       // copied as it is: text, vectors, C types, C function pointers
    SN_HOT_INT,
    SN_HOT_UINT,
    SN_HOT_FLOAT,
    SN_HOT_BOOL,
    SN_HOT_ENUM,
    SN_HOT_STRUCT,      // a struct or a tuple, whose fields are named 0, 1 and so on
    SN_HOT_UNION,
    SN_HOT_ARRAY,
    SN_HOT_LIST,        // a pointer to the items, their count and the room for them
    SN_HOT_SLICE,       // a pointer to the items and their count
    SN_HOT_PTR,
    SN_HOT_FN,          // a function value: a C function and its environment
};

struct sn_hot_type;

typedef struct sn_hot_field
{
    const char *name;
    long long offset;
    const struct sn_hot_type *type;
} sn_hot_field;

typedef struct sn_hot_member
{
    const char *name;
    long long value;
} sn_hot_member;

typedef struct sn_hot_type
{
    const char *name;                   // the C name, versioned: one name is one layout
    int kind;
    int count;                          // fields or members
    int keep;                           // a struct marked @keep, whose values a reset leaves alone
    long long size;
    long long align;
    const struct sn_hot_type *elem;     // of an array, list, slice or pointer; 0 for a raw pointer
    long long length;                   // of an array
    const sn_hot_field *fields;
    const sn_hot_member *members;
    const void *start;                  // a struct with its field defaults, or 0 for all zeros
} sn_hot_type;

// Storage that lives as long as the program: a global (kind 1), one marked @keep (4), or a var (2)
// or let (3) of main's top level, which has a flag that says it holds a value. plain marks a local
// declared without a value, which starts at its type's defaults.
typedef struct sn_hot_root
{
    const char *name;
    void *at;
    const sn_hot_type *type;
    _Bool *set;
    int kind;
    int plain;
} sn_hot_root;

#endif
