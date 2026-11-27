// A small C library for the bind suite (tools/test/reports.snail): snailc bind must write exactly
// demo.snail from it, and main.snail must build and run against that binding.
#pragma once
#include <stdint.h>

typedef uint32_t DEMO_WindowFlags;
#define DEMO_WINDOW_FAST 0x1u
#define DEMO_WINDOW_SAFE 0x2u
#define DEMO_WINDOW_UNSET (-1)    // not a DEMO_WindowFlags, which is unsigned

typedef enum DEMO_Mode
{
    DEMO_MODE_SUM,
    DEMO_MODE_MAX = 4
} DEMO_Mode;

// A callback type, and a struct holding a function pointer of its own.
typedef int (*DEMO_Visit)(void *user, int value);

typedef struct DEMO_Table
{
    int (*pick)(int a, int b);
    int count;
} DEMO_Table;

/**
 * Calls visit for each number from 0 up to n and adds up what it returns.
 *
 * \param visit the function called for each number.
 * \param user passed to visit unchanged.
 * \param n how many numbers.
 * \returns the sum of what visit returned.
 *
 * \since This line is left out of the binding.
 */
static inline int DEMO_Each(DEMO_Visit visit, void *user, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) sum += visit(user, i);
    return sum;
}

static inline int DEMO_Pick(const DEMO_Table *table)
{
    return table->pick(table->count, 3);
}

static inline DEMO_WindowFlags DEMO_Combine(DEMO_WindowFlags a, DEMO_WindowFlags b)
{
    return a | b;
}
