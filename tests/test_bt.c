/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <string.h>

#include "bt.h"

static int failures;

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                               \
        }                                                             \
    } while (0)

/* Each task appends a letter to the log, so tests can assert the exact order. */
typedef struct {
    char log[64];
    size_t len;
    bt_status_t script[8]; /* results of the "scripted" task, call by call */
    int calls;
} ctx_t;

static void record(void *ctx, char c)
{
    ctx_t *t = ctx;
    if (t->len + 1 < sizeof(t->log)) {
        t->log[t->len++] = c;
    }
}

static bt_status_t task_ok(void *ctx)   { record(ctx, 's'); return BT_SUCCESS; }
static bt_status_t task_ok2(void *ctx)  { record(ctx, 't'); return BT_SUCCESS; }
static bt_status_t task_fail(void *ctx) { record(ctx, 'f'); return BT_FAILURE; }
static bt_status_t task_run(void *ctx)  { record(ctx, 'r'); return BT_RUNNING; }

static bt_status_t task_scripted(void *ctx)
{
    ctx_t *t = ctx;
    record(ctx, 'x');
    return t->script[t->calls++];
}

BT_TASK(ok, task_ok);
BT_TASK(ok2, task_ok2);
BT_TASK(fail, task_fail);
BT_TASK(run, task_run);
BT_TASK(scripted, task_scripted);

static bt_status_t tick_once(const bt_node_t *root, ctx_t *ctx)
{
    bt_t bt;
    bt_reset(root);
    bt_init(&bt, root, ctx);
    return bt_tick(&bt);
}

/* Ticks `root` once on a fresh context and checks the result and the log. */
#define EXPECT(root, status_, log_)                  \
    do {                                             \
        ctx_t c_ = { .log = "" };                    \
        CHECK(tick_once((root), &c_) == (status_));  \
        CHECK(strcmp(c_.log, (log_)) == 0);          \
    } while (0)

static void test_sequence(void)
{
    BT_SEQUENCE(all_ok, &ok, &ok2, &ok);
    BT_SEQUENCE(middle_fails, &ok, &fail, &ok2);
    BT_SEQUENCE(middle_runs, &ok, &run, &ok2);
    BT_SEQUENCE(nested, &all_ok, &ok2);
    static const bt_node_t empty = { BT_TYPE_SEQUENCE, 0, 0, NULL, { NULL } };

    EXPECT(&all_ok, BT_SUCCESS, "sts");
    EXPECT(&middle_fails, BT_FAILURE, "sf");
    EXPECT(&middle_runs, BT_RUNNING, "sr");
    EXPECT(&nested, BT_SUCCESS, "stst");
    EXPECT(&empty, BT_SUCCESS, "");
}

static void test_priority(void)
{
    BT_PRIORITY(first_ok, &ok, &fail);
    BT_PRIORITY(middle_ok, &fail, &ok, &ok2);
    BT_PRIORITY(all_fail, &fail, &fail, &fail);
    BT_PRIORITY(first_runs, &run, &ok);
    static const bt_node_t empty = { BT_TYPE_PRIORITY, 0, 0, NULL, { NULL } };

    EXPECT(&first_ok, BT_SUCCESS, "s");
    EXPECT(&middle_ok, BT_SUCCESS, "fs");
    EXPECT(&all_fail, BT_FAILURE, "fff");
    EXPECT(&first_runs, BT_RUNNING, "r");
    EXPECT(&empty, BT_FAILURE, "");
}

static void test_decorators(void)
{
    BT_INVERT(inv_ok, &ok);
    BT_INVERT(inv_fail, &fail);
    BT_INVERT(inv_run, &run);
    BT_ALWAYS_SUCCEED(as_ok, &ok);
    BT_ALWAYS_SUCCEED(as_fail, &fail);
    BT_ALWAYS_SUCCEED(as_run, &run);
    BT_ALWAYS_FAIL(af_ok, &ok);
    BT_ALWAYS_FAIL(af_fail, &fail);
    BT_ALWAYS_FAIL(af_run, &run);
    BT_SEQUENCE(two_ok, &ok, &ok2);
    BT_ALWAYS_FAIL(af_sequence, &two_ok);

    EXPECT(&inv_ok, BT_FAILURE, "s");
    EXPECT(&inv_fail, BT_SUCCESS, "f");
    EXPECT(&inv_run, BT_RUNNING, "r");
    EXPECT(&as_ok, BT_SUCCESS, "s");
    EXPECT(&as_fail, BT_SUCCESS, "f");
    EXPECT(&as_run, BT_RUNNING, "r");
    EXPECT(&af_ok, BT_FAILURE, "s");
    EXPECT(&af_fail, BT_FAILURE, "f");
    EXPECT(&af_run, BT_RUNNING, "r");
    EXPECT(&af_sequence, BT_FAILURE, "st");
}

static void test_until_fail(void)
{
    BT_UNTIL_FAIL(until, &scripted);
    BT_UNTIL_FAIL(forever, &ok);
    BT_UNTIL_FAIL_N(two_per_tick, 2, &ok);
    BT_UNTIL_FAIL(immediate, &fail);
    ctx_t c = { .script = { BT_SUCCESS, BT_SUCCESS, BT_FAILURE } };
    ctx_t r = { .script = { BT_SUCCESS, BT_RUNNING, BT_FAILURE } };
    ctx_t f = { .log = "" };
    bt_t bt;

    EXPECT(&immediate, BT_SUCCESS, "f");
    EXPECT(&two_per_tick, BT_RUNNING, "ss");

    CHECK(tick_once(&until, &c) == BT_SUCCESS);
    CHECK(c.calls == 3);

    bt_init(&bt, &until, &r);
    CHECK(bt_tick(&bt) == BT_RUNNING);
    CHECK(r.calls == 2);
    CHECK(bt_tick(&bt) == BT_SUCCESS);
    CHECK(r.calls == 3);

    /* a child that never fails must not hang the caller */
    CHECK(tick_once(&forever, &f) == BT_RUNNING);
    CHECK(f.len == BT_UNTIL_FAIL_MAX);
}

static uint32_t fixed_value;
static uint32_t fixed_rand(void) { return fixed_value; }

static void test_random(void)
{
    BT_RANDOM(pick, &ok, &ok2, &fail);
    BT_SEQUENCE(around, &pick, &ok);
    BT_RANDOM(sticky, &scripted, &ok2);
    static uint8_t empty_state;
    static const bt_node_t empty =
        { BT_TYPE_RANDOM, 0, 0, NULL, { .running = &empty_state } };
    ctx_t c = { .log = "" };
    ctx_t s = { .script = { BT_RUNNING, BT_SUCCESS } };
    bt_t bt;
    int seen[3] = { 0, 0, 0 };
    int i;

    EXPECT(&empty, BT_FAILURE, "");

    /* the chosen child's result is reported, and the next sibling runs */
    bt_init(&bt, &around, &c);
    bt.rand = fixed_rand;
    fixed_value = 1;
    CHECK(bt_tick(&bt) == BT_SUCCESS);
    CHECK(strcmp(c.log, "ts") == 0);
    fixed_value = 2;
    CHECK(bt_tick(&bt) == BT_FAILURE);
    CHECK(strcmp(c.log, "tsf") == 0);

    /* a running child is resumed, whatever the generator says next */
    bt_init(&bt, &sticky, &s);
    bt.rand = fixed_rand;
    fixed_value = 0;
    CHECK(bt_tick(&bt) == BT_RUNNING);
    fixed_value = 1;
    CHECK(bt_tick(&bt) == BT_SUCCESS);
    CHECK(bt_tick(&bt) == BT_SUCCESS);
    CHECK(strcmp(s.log, "xxt") == 0);

    /* bt_reset drops the running child */
    memset(&s, 0, sizeof(s));
    s.script[0] = BT_RUNNING;
    fixed_value = 0;
    CHECK(bt_tick(&bt) == BT_RUNNING);
    bt_reset(&sticky);
    fixed_value = 1;
    CHECK(bt_tick(&bt) == BT_SUCCESS);
    CHECK(strcmp(s.log, "xt") == 0);

    /* the built-in generator reaches every child */
    bt_init(&bt, &pick, &c);
    bt_seed(&bt, 0);
    for (i = 0; i < 100; i++) {
        memset(&c, 0, sizeof(c));
        (void)bt_tick(&bt);
        seen[c.log[0] == 's' ? 0 : c.log[0] == 't' ? 1 : 2]++;
    }
    CHECK(seen[0] > 0 && seen[1] > 0 && seen[2] > 0);
}

static void test_restarts_from_root(void)
{
    BT_SEQUENCE(seq, &ok, &run);
    ctx_t c = { .log = "" };
    bt_t bt;

    bt_init(&bt, &seq, &c);
    CHECK(bt_tick(&bt) == BT_RUNNING);
    CHECK(bt_tick(&bt) == BT_RUNNING);
    CHECK(strcmp(c.log, "srsr") == 0);
}

static int skip;

static bt_status_t gate(bt_t *bt, const bt_node_t *child)
{
    return skip ? BT_FAILURE : bt_node_tick(bt, child);
}

static void test_custom_and_invalid(void)
{
    BT_DECORATOR(gated, gate, &ok);
    BT_TASK(no_fn, NULL);
    static const bt_node_t no_child = { BT_TYPE_INVERT, 0, 0, NULL, { NULL } };

    skip = 0;
    EXPECT(&gated, BT_SUCCESS, "s");
    skip = 1;
    EXPECT(&gated, BT_FAILURE, "");
    EXPECT(&no_fn, BT_FAILURE, "");
    EXPECT(&no_child, BT_FAILURE, "");
    EXPECT(NULL, BT_FAILURE, "");
}

int main(void)
{
    test_sequence();
    test_priority();
    test_decorators();
    test_until_fail();
    test_random();
    test_restarts_from_root();
    test_custom_and_invalid();

    if (failures != 0) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
