---
name: behaviortree-c
description: Use when writing or reviewing C or C++ code that uses the behaviortree-c library (bt.h, bt_tick, BT_SEQUENCE, BT_PRIORITY), such as behaviour logic for a robot or microcontroller firmware, or when a tree built with it behaves unexpectedly.
---

# behaviortree-c

A behaviour tree in C99 for microcontrollers: `bt.h` and `bt.c`, no heap.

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

1. A task is `bt_status_t fn(void *ctx)` and returns its status. There is no
   `task->success()` call.
2. Define children before parents, and pass them as `&node`.
3. Never block. Return `BT_RUNNING` and continue on the next tick.
4. Every tick starts at the root. Earlier tasks in a sequence run again, so
   they must be safe to repeat: check a sensor or a flag.
5. No halt or finish hook exists. Clear the outputs before each tick, let tasks
   set them, and apply them after the tick.
6. Priority order is importance: safety first, idle behaviour last.
7. State goes in the context, not in globals or nodes. Nodes are `const`.
8. A `BT_DECORATOR` function cannot tell its nodes apart; state it keeps is
   shared between them.
9. `BT_RANDOM` needs `bt_seed()` or `tree.rand`, and must not be shared by two
   `bt_t` instances.
10. Do not add `malloc` or build nodes at run time. Use the `BT_*` macros.
11. Tick one tree from one place, never from both an interrupt and the main loop.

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
| an action repeats | the task does not check whether it is already done |
| an output stays on | the branch was left and nothing switched it off |
| until-fail returns running | the child succeeded `n` times without failing |
| link error for `bt_tick` | `bt.c` is not in the build |

## Check your work

Test tasks on the host: fill the context by hand, call `bt_tick()`, and compare
the status and the outputs. The library needs no hardware.

Full reference: `docs/api.md` and `docs/guide.md` in the library repository.
