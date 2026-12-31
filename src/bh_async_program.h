/* SPDX-License-Identifier: Apache-2.0 */
/* bh_async_program.h - pending / ready / swap state machine for a program
 * that may be linked asynchronously with GL_KHR_parallel_shader_compile.
 *
 * The engine never blocks the draw thread on a fragment compile if it can help
 * it. While a new program is pending the previous one keeps drawing (or, on
 * the very first program of the process, a loading frame is shown). The state
 * machine is deliberately separated from GL so the transitions are unit
 * tested with a fake compile-status source (tests/test_bh_async_program.c).
 *
 * States:
 *   IDLE      nothing in flight; `current` is what is being drawn.
 *   PENDING   a new program is compiling/linking; `current` (may be 0) is
 *             still drawn while `pending` completes.
 *   READY     the pending program finished successfully; the next draw swaps.
 *   FAILED    the pending program failed; keep `current`, drop `pending`.
 */
#ifndef BH_ASYNC_PROGRAM_H
#define BH_ASYNC_PROGRAM_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BH_ASYNC_IDLE = 0,
    BH_ASYNC_PENDING,
    BH_ASYNC_READY,
    BH_ASYNC_FAILED
} BhAsyncState;

/* What the caller must do after a step. */
typedef enum {
    BH_ASYNC_NOTHING = 0,   /* keep drawing `current` (or the loading frame) */
    BH_ASYNC_SWAP            /* `current` is now the pending program */
} BhAsyncAction;

typedef struct {
    BhAsyncState state;
    unsigned pending, current;   /* program handles, 0 = none */
    int failed;                  /* consecutive failures */
    unsigned started_ms;         /* when the pending compile started */
    unsigned last_query_ms;      /* when the completion was last polled */
    unsigned loading_ms;         /* when the loading frame was last painted */
} BhAsyncProgram;

/* Poll cadence: completion status is queried at most once per interval. */
#define BH_ASYNC_POLL_MS 16u
/* On the first program of a process the draw loop must paint a loading frame
 * no less often than this while the compile runs. */
#define BH_ASYNC_LOADING_MS 100u

static inline void bh_async_init(BhAsyncProgram *a)
{
    a->state = BH_ASYNC_IDLE;
    a->pending = 0;
    a->current = 0;
    a->failed = 0;
    a->started_ms = 0;
    a->last_query_ms = 0;
    a->loading_ms = 0;
}

/* Start a pending compile. `pending` is the handle of the program that is
 * compiling/linking (the caller creates it and passes it here; 0 is never a
 * valid handle), `previous` is the program being drawn meanwhile (0 on the
 * very first one). Any older pending program is the caller's to delete before
 * calling; the state machine never owns GL handles for it. When `ok` is 0 the
 * start itself failed: the state goes straight to FAILED, `pending` is dropped
 * and `current` is left drawing, exactly as a failed link leaves it. */
static inline void bh_async_begin(BhAsyncProgram *a, unsigned pending, unsigned previous,
                                  int ok, unsigned now_ms)
{
    a->state = ok ? BH_ASYNC_PENDING : BH_ASYNC_FAILED;
    a->pending = ok ? pending : 0;
    a->current = previous;
    a->started_ms = now_ms;
    a->last_query_ms = now_ms;
    a->loading_ms = now_ms;   /* a fresh compile deserves a fresh loading frame */
}

/* Feed the fake compile status:
 *   done      = the program is past compilation/link
 *   ok        = the link succeeded (only meaningful when done)
 *   now_ms    = the fake clock
 * Returns BH_ASYNC_SWAP the first time a ready program is drawn, then
 * BH_ASYNC_NOTHING. When the program fails, state becomes BH_ASYNC_FAILED and
 * `current` is left untouched. */
static inline BhAsyncAction bh_async_step(BhAsyncProgram *a, int done, int ok, unsigned now_ms)
{
    if (a->state == BH_ASYNC_PENDING) {
        if (now_ms - a->last_query_ms < BH_ASYNC_POLL_MS) return BH_ASYNC_NOTHING;
        a->last_query_ms = now_ms;
        if (!done) return BH_ASYNC_NOTHING;
        if (ok) {
            a->state = BH_ASYNC_READY;
        } else {
            a->state = BH_ASYNC_FAILED;
            a->pending = 0;
            a->failed++;
        }
    }
    if (a->state == BH_ASYNC_READY) {
        a->current = a->pending;
        a->pending = 0;
        a->state = BH_ASYNC_IDLE;
        return BH_ASYNC_SWAP;
    }
    return BH_ASYNC_NOTHING;
}

/* True while nothing but the loading frame can be drawn: the very first
 * program is still compiling. */
static inline int bh_async_wants_loading(BhAsyncProgram *a)
{
    return a->state == BH_ASYNC_PENDING && a->current == 0;
}

/* Should the loading frame be repainted now? */
static inline int bh_async_loading_due(const BhAsyncProgram *a, unsigned now_ms)
{
    return a->state == BH_ASYNC_PENDING && a->current == 0 &&
           now_ms - a->loading_ms >= BH_ASYNC_LOADING_MS;
}

#ifdef __cplusplus
}
#endif

#endif
