#include <string.h>

typedef struct CPoint { int x; int y; int type; } CPoint;
typedef union CValue { int i; float f; } CValue;
typedef enum CColor { C_RED = 0, C_GREEN = 5, C_BLUE } CColor;
typedef unsigned int CFlags;
typedef struct CHandle CHandle;

#define C_FLAG_A (1u << 0)
#define C_FLAG_B (1u << 3)
#define C_GREETING "hello from C"

static inline int cpoint_sum(const CPoint *p) { return p->x + p->y; }
static inline const char *ccolor_name(CColor c) { return c == C_RED ? "red" : c == C_GREEN ? "green" : "blue"; }
static inline CHandle *chandle_make(void) { static int dummy; return (CHandle *)&dummy; }
static inline int chandle_ok(CHandle *h) { return h != 0; }
static inline unsigned cflags_count(CFlags f) { return (unsigned)__builtin_popcount(f); }
static inline size_t ctext_len(const char *s) { return strlen(s); }
static inline void *cbytes(void) { static unsigned char b[4] = { 1, 2, 3, 4 }; return b; }
static inline char **cwords(void) { static char a[] = "snail", b[] = "shell"; static char *w[] = { a, b, 0 }; return w; }
