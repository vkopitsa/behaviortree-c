// SPDX-License-Identifier: Apache-2.0
// Compile-only: every BT_* macro must be accepted by a C++11 compiler.
#include "bt.h"

static bt_status_t work(void *ctx) { return ctx ? BT_SUCCESS : BT_FAILURE; }
static bt_status_t pass(bt_t *bt, const bt_node_t *child)
{
    return bt_node_tick(bt, child);
}

BT_TASK(task, work);
BT_SEQUENCE(sequence, &task, &task);
BT_PRIORITY(priority, &sequence, &task);
BT_RANDOM(random_pick, &task, &priority);
BT_INVERT(invert, &random_pick);
BT_ALWAYS_SUCCEED(succeed, &invert);
BT_ALWAYS_FAIL(fail, &succeed);
BT_UNTIL_FAIL(until, &fail);
BT_UNTIL_FAIL_N(until_n, 3, &until);
BT_DECORATOR(root, pass, &until_n);

bt_status_t cxx_check(void *ctx)
{
    bt_t tree;
    bt_init(&tree, &root, ctx);
    return bt_tick(&tree);
}
