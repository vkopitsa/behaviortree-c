/*
 * SPDX-License-Identifier: Apache-2.0
 * Time per tick on the host. The trees match behaviortree-go's bench_test.go.
 */
#include <stdio.h>
#include <time.h>

#include "bt.h"

#define TICKS 20000000L
#define ROUNDS 5

static int calls;

static bt_status_t ok(void *ctx)   { (void)ctx; return BT_SUCCESS; }
static bt_status_t fail(void *ctx) { (void)ctx; return BT_FAILURE; }

static bt_status_t fifth_fails(void *ctx)
{
    (void)ctx;
    if (++calls < 5) {
        return BT_SUCCESS;
    }
    calls = 0;
    return BT_FAILURE;
}

BT_TASK(t_ok, ok);
BT_TASK(t_fail, fail);
BT_TASK(t_fifth, fifth_fails);

BT_SEQUENCE(seq_ok, &t_ok, &t_ok, &t_ok);
BT_SEQUENCE(seq_fail, &t_ok, &t_fail, &t_ok);
BT_PRIORITY(prio_ok, &t_fail, &t_fail, &t_ok);
BT_PRIORITY(prio_fail, &t_fail, &t_fail, &t_fail);
BT_ALWAYS_SUCCEED(succeed, &t_fail);
BT_ALWAYS_FAIL(always_fail, &t_ok);
BT_INVERT(invert, &t_ok);
BT_UNTIL_FAIL(until, &t_fifth);

static double run(const bt_node_t *root)
{
    double best = 0;
    volatile bt_status_t sink;
    bt_t tree;
    int round;
    long i;

    bt_init(&tree, root, NULL);
    for (round = 0; round < ROUNDS; round++) {
        clock_t start = clock();
        double ns;

        for (i = 0; i < TICKS; i++) {
            sink = bt_tick(&tree);
        }
        ns = (double)(clock() - start) * 1e9 / CLOCKS_PER_SEC / TICKS;
        if (round == 0 || ns < best) {
            best = ns;
        }
    }
    (void)sink;
    return best;
}

int main(void)
{
    static const struct {
        const char *name;
        const bt_node_t *root;
    } cases[] = {
        { "sequence, 3 succeed", &seq_ok },
        { "sequence, 2nd fails", &seq_fail },
        { "priority, 3rd succeeds", &prio_ok },
        { "priority, 3 fail", &prio_fail },
        { "always succeed", &succeed },
        { "always fail", &always_fail },
        { "invert", &invert },
        { "until fail, 5 iterations", &until },
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        printf("%-26s %6.2f ns/tick\n", cases[i].name, run(cases[i].root));
    }
    return 0;
}
