/* SPDX-License-Identifier: Apache-2.0 */
#include "bt.h"

#define BT_DEFAULT_SEED 0x2545F491u

void bt_init(bt_t *bt, const bt_node_t *root, void *ctx)
{
    bt->root = root;
    bt->ctx = ctx;
    bt->rand = NULL;
    bt->seed = BT_DEFAULT_SEED;
}

void bt_seed(bt_t *bt, uint32_t seed)
{
    /* xorshift never leaves zero */
    bt->seed = seed != 0 ? seed : BT_DEFAULT_SEED;
}

static uint32_t next_random(bt_t *bt)
{
    uint32_t x;

    if (bt->rand != NULL) {
        return bt->rand();
    }
    x = bt->seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    bt->seed = x;
    return x;
}

/* Sequence and priority differ only in the status that moves them on. */
static bt_status_t tick_in_order(bt_t *bt, const bt_node_t *node,
                                 bt_status_t next_on)
{
    uint8_t i;

    for (i = 0; i < node->count; i++) {
        bt_status_t status = bt_node_tick(bt, node->children[i]);
        if (status != next_on) {
            return status;
        }
    }
    return next_on;
}

static bt_status_t tick_random(bt_t *bt, const bt_node_t *node)
{
    uint8_t i;
    bt_status_t status;

    if (node->count == 0) {
        return BT_FAILURE;
    }
    if (*node->u.running != 0) {
        i = (uint8_t)(*node->u.running - 1);
    } else {
        i = (uint8_t)(next_random(bt) % node->count);
    }
    status = bt_node_tick(bt, node->children[i]);
    *node->u.running = status == BT_RUNNING ? (uint8_t)(i + 1) : 0;
    return status;
}

static bt_status_t tick_until_fail(bt_t *bt, const bt_node_t *node,
                                   const bt_node_t *child)
{
    uint16_t left = node->limit != 0 ? node->limit : BT_UNTIL_FAIL_MAX;

    while (left-- > 0) {
        bt_status_t status = bt_node_tick(bt, child);
        if (status == BT_FAILURE) {
            return BT_SUCCESS;
        }
        if (status == BT_RUNNING) {
            break;
        }
    }
    return BT_RUNNING;
}

bt_status_t bt_node_tick(bt_t *bt, const bt_node_t *node)
{
    const bt_node_t *child;
    bt_status_t status;

    if (node == NULL) {
        return BT_FAILURE;
    }

    switch (node->type) {
    case BT_TYPE_TASK:
        return node->u.task != NULL ? node->u.task(bt->ctx) : BT_FAILURE;
    case BT_TYPE_SEQUENCE:
        return tick_in_order(bt, node, BT_SUCCESS);
    case BT_TYPE_PRIORITY:
        return tick_in_order(bt, node, BT_FAILURE);
    case BT_TYPE_RANDOM:
        return tick_random(bt, node);
    default:
        break;
    }

    /* everything below wraps exactly one child */
    if (node->count == 0) {
        return BT_FAILURE;
    }
    child = node->children[0];

    switch (node->type) {
    case BT_TYPE_UNTIL_FAIL:
        return tick_until_fail(bt, node, child);
    case BT_TYPE_DECORATOR:
        return node->u.decorator != NULL ? node->u.decorator(bt, child)
                                         : BT_FAILURE;
    case BT_TYPE_INVERT:
    case BT_TYPE_ALWAYS_SUCCEED:
    case BT_TYPE_ALWAYS_FAIL:
        status = bt_node_tick(bt, child);
        if (status == BT_RUNNING) {
            return BT_RUNNING;
        }
        if (node->type == BT_TYPE_INVERT) {
            return status == BT_SUCCESS ? BT_FAILURE : BT_SUCCESS;
        }
        return node->type == BT_TYPE_ALWAYS_SUCCEED ? BT_SUCCESS : BT_FAILURE;
    default:
        return BT_FAILURE;
    }
}

bt_status_t bt_tick(bt_t *bt)
{
    return bt_node_tick(bt, bt->root);
}

void bt_reset(const bt_node_t *node)
{
    uint8_t i;

    if (node == NULL) {
        return;
    }
    if (node->type == BT_TYPE_RANDOM) {
        *node->u.running = 0;
    }
    for (i = 0; i < node->count; i++) {
        bt_reset(node->children[i]);
    }
}
