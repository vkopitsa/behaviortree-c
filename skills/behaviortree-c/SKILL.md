---
name: behaviortree-c
description: Use when you write or review C or C++ code that uses the behaviortree-c library (bt.h, bt_tick, BT_SEQUENCE, BT_PRIORITY). Examples are robot logic and microcontroller firmware. Also use when such a tree behaves incorrectly.
---

# behaviortree-c

behaviortree-c is a C99 behaviour tree for microcontrollers. It has two files, `bt.h` and `bt.c`. It does not use the heap.

## Shape of a program

```c
#include "bt.h"

typedef struct { int temperature; } device_t;

static bt_status_t too_hot(void *ctx)
{
    const device_t *dev = (const device_t *)ctx;
    return dev->temperature > 70 ? BT_SUCCESS : BT_FAILURE;
}

static bt_status_t cool(void *ctx) { (void)ctx; return BT_RUNNING; }
static bt_status_t work(void *ctx) { (void)ctx; return BT_SUCCESS; }

BT_TASK(too_hot_task, too_hot);
BT_TASK(cool_task, cool);
BT_TASK(work_task, work);

BT_SEQUENCE(protect, &too_hot_task, &cool_task);
BT_PRIORITY(root, &protect, &work_task);

void device_step(device_t *dev)
{
    static bt_t tree;
    if (tree.root == NULL) {
        bt_init(&tree, &root, dev);
    }
    (void)bt_tick(&tree);
}
```

## Rules

1. Write each task as `bt_status_t fn(void *ctx)`. Return the status. No
   `task->success()` call exists.
2. Define children before parents. Pass each child as `&node`.
3. Never block. Return `BT_RUNNING`. Continue the work on the next tick.
4. Every tick starts at the root, so earlier tasks in a sequence run again.
   Make them safe to repeat. Check a sensor or a flag.
5. No halt or finish hook exists. Clear the outputs before each tick. Let the
   tasks set them. Apply them after the tick.
6. Order the children of a priority by importance. Put safety first and idle behaviour last.
7. Keep state in the context, not in globals or nodes. Nodes are `const`.
8. A `BT_DECORATOR` function does not know which node called it. Its nodes share
   its state.
9. For `BT_RANDOM`, call `bt_seed()` or set `tree.rand`. Do not share a random
   node between two `bt_t` instances.
10. Do not add `malloc` or build nodes at run time. Use the `BT_*` macros.
11. Tick each tree from one place. Never tick it from an interrupt and also from the main loop.

## Nodes

| Need | Macro |
|---|---|
| do A, then B | `BT_SEQUENCE` |
| first option that works | `BT_PRIORITY` |
| any one of these | `BT_RANDOM` |
| "not" | `BT_INVERT` |
| result must not matter | `BT_ALWAYS_SUCCEED`, `BT_ALWAYS_FAIL` |
| repeat until it fails | `BT_UNTIL_FAIL`, `BT_UNTIL_FAIL_N` |
| guard, time limit, retry | `BT_DECORATOR` |

## Debugging

| Symptom | Likely cause |
|---|---|
| a branch never runs | an earlier priority child always returns success or running |
| an action repeats | the task does not check if the work is complete |
| an output stays on | the tree stopped the branch, and no code cleared the output |
| until-fail returns running | the child succeeded `n` times without failing |
| link error for `bt_tick` | `bt.c` is not in the build |

## Check your work

Test the tasks on the host:

1. Set the values in the context by hand.
2. Call `bt_tick()`.
3. Compare the status and the outputs with the expected values.

The library needs no hardware.

For the full reference, read `docs/api.md` and `docs/guide.md` in the library repository.
