/* SPDX-License-Identifier: Apache-2.0 */
/* Test the async program state machine (src/bh_async_program.h).
 *
 * The state machine tracks the in-flight program by HANDLE: bh_async_begin()
 * receives the pending program's handle, bh_async_step() swaps it into
 * `current` when the link completes, and a failed start or a failed link must
 * leave `current` untouched and `pending` cleared. The handles here are fake
 * (7 / 42 / 99); nothing GL-related is involved.
 */
#include "bh_async_program.h"

#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(func) do { \
    tests_run++; \
    printf("Test: %s... ", #func); \
    if (func()) { \
        tests_passed++; \
        printf("PASS\n"); \
    } else { \
        printf("FAIL\n"); \
    } \
} while(0)

/* A successful start tracks the pending handle, keeps drawing `previous`,
 * and swaps to the pending handle exactly once when the link completes. */
static int test_begin_tracks_pending_handle(void)
{
    BhAsyncProgram a;
    bh_async_init(&a);
    bh_async_begin(&a, 42u, 7u, 1, 100u);

    if (a.state != BH_ASYNC_PENDING) return 0;
    if (a.pending != 42u) return 0;
    if (a.current != 7u) return 0;

    /* Not done yet: no swap, handle still pending. */
    if (bh_async_step(&a, 0, 0, 200u) != BH_ASYNC_NOTHING) return 0;
    if (a.pending != 42u || a.current != 7u) return 0;

    /* Done and linked: the next step swaps current to the pending handle. */
    if (bh_async_step(&a, 1, 1, 300u) != BH_ASYNC_SWAP) return 0;
    if (a.state != BH_ASYNC_IDLE) return 0;
    if (a.current != 42u) return 0;
    if (a.pending != 0u) return 0;

    /* After the swap there is nothing left to do. */
    if (bh_async_step(&a, 1, 1, 400u) != BH_ASYNC_NOTHING) return 0;
    if (a.current != 42u) return 0;
    return 1;
}

/* Distinct programs must be distinguishable: two sequential compiles of
 * different handles must swap to the handle that was actually begun. */
static int test_distinct_handles_across_successive_compiles(void)
{
    BhAsyncProgram a;
    bh_async_init(&a);

    bh_async_begin(&a, 7u, 0u, 1, 0u);
    if (bh_async_step(&a, 1, 1, 100u) != BH_ASYNC_SWAP) return 0;
    if (a.current != 7u) return 0;

    bh_async_begin(&a, 99u, 7u, 1, 200u);
    if (bh_async_step(&a, 1, 1, 300u) != BH_ASYNC_SWAP) return 0;
    if (a.current != 99u) return 0;
    if (a.pending != 0u) return 0;
    return 1;
}

/* A failed start goes straight to FAILED, drops the pending handle and keeps
 * drawing `previous` -- never leaves pending set while FAILED. */
static int test_failed_start_clears_pending(void)
{
    BhAsyncProgram a;
    bh_async_init(&a);
    bh_async_begin(&a, 42u, 7u, 0, 100u);

    if (a.state != BH_ASYNC_FAILED) return 0;
    if (a.pending != 0u) return 0;
    if (a.current != 7u) return 0;
    /* A failed start must never swap. */
    if (bh_async_step(&a, 1, 1, 200u) != BH_ASYNC_NOTHING) return 0;
    if (a.current != 7u) return 0;
    return 1;
}

/* A failed link leaves `current` untouched, clears `pending` and counts the
 * failure; the next begin starts fresh. */
static int test_failed_link_keeps_current(void)
{
    BhAsyncProgram a;
    bh_async_init(&a);
    bh_async_begin(&a, 42u, 7u, 1, 0u);
    if (bh_async_step(&a, 1, 0, 100u) != BH_ASYNC_NOTHING) return 0;

    if (a.state != BH_ASYNC_FAILED) return 0;
    if (a.pending != 0u) return 0;
    if (a.current != 7u) return 0;
    if (a.failed != 1) return 0;

    bh_async_begin(&a, 99u, 7u, 1, 200u);
    if (a.state != BH_ASYNC_PENDING) return 0;
    if (a.pending != 99u) return 0;
    if (bh_async_step(&a, 1, 1, 300u) != BH_ASYNC_SWAP) return 0;
    if (a.current != 99u) return 0;
    return 1;
}

/* The loading-frame helpers only fire while the very first program (current
 * == 0) is pending, and the repaint interval is respected. */
static int test_loading_frame_gating(void)
{
    BhAsyncProgram a;
    bh_async_init(&a);
    if (bh_async_wants_loading(&a)) return 0;

    bh_async_begin(&a, 7u, 0u, 1, 0u);
    if (!bh_async_wants_loading(&a)) return 0;
    if (bh_async_loading_due(&a, 50u)) return 0;   /* below the interval */
    if (!bh_async_loading_due(&a, 100u)) return 0; /* interval reached */

    /* With a program already drawn, no loading frame is ever wanted. */
    bh_async_begin(&a, 42u, 7u, 1, 200u);
    if (bh_async_wants_loading(&a)) return 0;
    if (bh_async_loading_due(&a, 1000u)) return 0;
    return 1;
}

int main(void)
{
    printf("=== bh_async_program tests ===\n");

    TEST(test_begin_tracks_pending_handle);
    TEST(test_distinct_handles_across_successive_compiles);
    TEST(test_failed_start_clears_pending);
    TEST(test_failed_link_keeps_current);
    TEST(test_loading_frame_gating);

    printf("\n=== Results: %d/%d tests passed ===\n", tests_passed, tests_run);

    return (tests_passed == tests_run) ? 0 : 1;
}