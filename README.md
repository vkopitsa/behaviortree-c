# behaviortree-c

[![test](https://github.com/vkopitsa/behaviortree-c/actions/workflows/test.yml/badge.svg?branch=main)](https://github.com/vkopitsa/behaviortree-c/actions/workflows/test.yml)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
![C99](https://img.shields.io/badge/C-99-00599C.svg)
![Cortex-M0+](https://img.shields.io/badge/Cortex--M0%2B-384%20bytes-brightgreen.svg)

behaviortree-c is a behaviour tree library for microcontrollers and small
devices. It is a C99 port of
[behaviortree-go](https://github.com/vkopitsa/behaviortree-go).

- Two files: `include/bt.h` and `src/bt.c`
- No heap, no libc calls
- Tree nodes are `const`, so they stay in flash
- 384 bytes of code (Cortex-M0+, `-Os`)
- No static RAM in the library. Each `BT_RANDOM` node adds 1 byte.
- You can define trees in C99, or in C++11 and later (Arduino)

## Documentation

- [Guide](docs/guide.md): how a tick works, patterns, common mistakes
- [API reference](docs/api.md)
- [Robot vacuum example](examples/vacuum.c): a realistic controller that uses
  every node type
- [Skill for AI agents](skills/behaviortree-c/SKILL.md): to use it with Claude
  Code, copy the `skills/behaviortree-c` folder into `.claude/skills/` in your
  project

## Quick start

```c
#include "bt.h"

static bt_status_t battery_ok(void *ctx) { /* ... */ return BT_SUCCESS; }
static bt_status_t recharge(void *ctx)   { /* ... */ return BT_RUNNING; }
static bt_status_t drive(void *ctx)      { /* ... */ return BT_SUCCESS; }

BT_TASK(battery_ok_task, battery_ok);
BT_TASK(recharge_task, recharge);
BT_TASK(drive_task, drive);

BT_PRIORITY(power, &battery_ok_task, &recharge_task);
BT_SEQUENCE(root, &power, &drive_task);

int main(void)
{
    static robot_t robot; /* your own data */
    bt_t tree;

    bt_init(&tree, &root, &robot);
    for (;;) {
        bt_tick(&tree);
        delay_ms(100);
    }
}
```

Copy `bt.h` and `bt.c` into your firmware project. Use the `BT_*` macros at file
scope or inside a function. Each macro declares a `static const bt_node_t`.

## Nodes

| Macro | Result |
|---|---|
| `BT_TASK(name, fn)` | whatever `fn(ctx)` returns |
| `BT_SEQUENCE(name, &a, &b, ...)` | runs the children in order and stops at the first one that does not succeed |
| `BT_PRIORITY(name, &a, &b, ...)` | runs the children in order and stops at the first one that does not fail |
| `BT_RANDOM(name, &a, &b, ...)` | runs one random child, and keeps that child while it returns running |
| `BT_INVERT(name, &child)` | swaps success and failure |
| `BT_ALWAYS_SUCCEED(name, &child)` | success, or running if the child returns running |
| `BT_ALWAYS_FAIL(name, &child)` | failure, or running if the child returns running |
| `BT_UNTIL_FAIL(name, &child)` | repeats the child until it fails, then succeeds |
| `BT_UNTIL_FAIL_N(name, n, &child)` | the same, with at most `n` iterations per tick |
| `BT_DECORATOR(name, fn, &child)` | your function decides when to tick the child |

A custom decorator, for example a guard:

```c
static bt_status_t only_when_armed(bt_t *bt, const bt_node_t *child)
{
    robot_t *robot = bt->ctx;
    return robot->armed ? bt_node_tick(bt, child) : BT_FAILURE;
}

BT_DECORATOR(guarded_drive, only_when_armed, &drive_task);
```

## Behaviour to know about

- **Every tick starts at the root.** Assume that the second task of a sequence
  returns running. On the next tick, the sequence runs the first task again, as
  in the Go version. A branch with higher priority can thus take control on any
  tick.
- **The tree does not tell a task that it stopped ticking it.** Clear all outputs
  before each tick, or switch them off in the branch that takes control.
- **`BT_RANDOM` remembers its running child**, also if the tree used another
  branch after that. `bt_reset(&node)` clears this memory.
- **`BT_RANDOM` keeps that memory with the node**, not with the `bt_t`. Two tree
  instances must not share a random node.
- **Random numbers** come from a built-in xorshift32 generator. The order is the
  same after every boot, unless you call `bt_seed()`. To use a hardware RNG, set
  `tree.rand = my_rng;` after `bt_init()`.
- **Stack use** increases with the depth of the tree. On Cortex-M0+ at `-Os`,
  `bt_node_tick` uses 16 bytes for each level. An unoptimised build uses more.
  Your own functions also use stack.
- **Not thread or interrupt safe.** Tick a tree from one context.
- **Limits:** 255 children per node.
- **AVR:** the compiler copies `const` data to RAM. This library does not use
  `PROGMEM`.

## Performance

### Memory (Cortex-M0+, arm-none-eabi-gcc 15.2, `-Os`)

| What | Flash | RAM |
|---|---|---|
| library code | 384 bytes | 0 |
| each node | 12 bytes, plus 4 per child | 0 |
| each `BT_RANDOM` node | as above | 1 byte more |
| each tree instance (`bt_t`) | 0 | 16 bytes |

Stack: `bt_tick` uses 8 bytes. Each level of the tree uses 16 bytes. Your tasks
and custom decorators use more. A tick never allocates memory.

### Speed

The table shows the time for one tick on an Apple M3 Pro (`-O2`). The Go column
shows the same trees in behaviortree-go (Go 1.27.1) on the same machine.

| Tree | C | Go |
|---|---|---|
| sequence, 3 children succeed | 6.4 ns | 22.3 ns |
| sequence, 2nd child fails | 6.3 ns | 16.1 ns |
| priority, 3rd child succeeds | 7.7 ns | 21.7 ns |
| priority, 3 children fail | 6.2 ns | 24.1 ns |
| always succeed | 3.2 ns | 8.2 ns |
| always fail | 3.4 ns | 7.5 ns |
| invert | 3.0 ns | 7.4 ns |
| until fail, 5 iterations | 9.9 ns | 31.8 ns |

These are desktop numbers. Use them to compare the two libraries. They do not
give the time of a tick on a microcontroller. No one measured that time yet.

The tasks in this test do nothing, so the numbers show the cost of the tree only.
In a real device, your sensor reads and drivers usually use most of the time. A
tick that visits more nodes does more work.

Run `make bench` to measure on your machine, and `make size` for the memory
figures.

## Differences from behaviortree-go

| Go | C |
|---|---|
| a task calls `Success()`, `Fail()` or `Running()` | a task returns `BT_SUCCESS`, `BT_FAILURE` or `BT_RUNNING` |
| the program allocates nodes at run time | nodes are static and `const` |
| `Start()` and `Finish()` hooks on every node | no hooks |
| `UntilFail` loops with no limit | after `BT_UNTIL_FAIL_MAX` (16) iterations in one tick, it returns running |
| an empty priority or random node reports no result | it returns failure |
| `Random` does not pass its child's result to its parent | it does |

An empty sequence succeeds in the two versions. The macros need one child or
more, so you can make an empty node only by hand.

## Build

```bash
make test       # unit tests
make cxx        # checks that the macros compile as C++11
make examples   # build/running, build/guard_dog and build/vacuum
make bench      # time per tick on this machine
make size       # Cortex-M0+ size and stack use, needs arm-none-eabi-gcc
```

## License

Apache License 2.0, the same as behaviortree-go.
