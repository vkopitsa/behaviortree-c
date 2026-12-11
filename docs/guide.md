# Guide

## Words used here

- **Task**: a leaf of the tree. It is your function. It checks one thing or does one thing.
- **Node**: any element of the tree: a task, a composite or a decorator.
- **Tick**: one pass through the tree, started by `bt_tick()`.
- **Context**: your own data. Every task gets the pointer that you give to `bt_init()`.

## Statuses

Every node reports one of three results.

| Status | Meaning |
|---|---|
| `BT_SUCCESS` | done, or the condition is true |
| `BT_FAILURE` | cannot do it, or the condition is false |
| `BT_RUNNING` | started, not finished yet |

## How a tick works

A tick starts at the root every time.

- A **sequence** means "do this, then this". It stops at the first child that
  returns failure or running.
- A **priority** means "do the first thing that works". It stops at the first child
  that returns success or running.

```c
static bt_status_t battery_ok(void *ctx)
{
    robot_t *robot = ctx;
    return robot->battery > 20 ? BT_SUCCESS : BT_FAILURE;
}

static bt_status_t go_to_charger(void *ctx)
{
    robot_t *robot = ctx;
    if (at_charger(robot)) {
        return BT_SUCCESS;
    }
    drive_to_charger(robot);
    return BT_RUNNING;
}

static bt_status_t patrol(void *ctx)
{
    drive_forward(ctx);
    return BT_RUNNING;
}

BT_TASK(battery_ok_task, battery_ok);
BT_TASK(charge_task, go_to_charger);
BT_TASK(patrol_task, patrol);

BT_PRIORITY(power, &battery_ok_task, &charge_task);
BT_SEQUENCE(root, &power, &patrol_task);
```

With a charged battery, `power` succeeds and the robot patrols. With a low one,
`power` runs `go_to_charger`, returns running, and `patrol` is not ticked.

Define children before their parents.

## Writing tasks

**Do not block.** A task that waits in a loop or calls a delay stops the whole
tree. Start the work and return `BT_RUNNING`. Check the work again on the next
tick.

**Make each task safe to repeat.** Each tick starts at the root. While a later
task returns running, the tree calls the earlier tasks again. Check the real
state first, so that a second call does no harm:

```c
static bt_status_t open_door(void *ctx)
{
    robot_t *robot = ctx;
    if (door_is_open(robot)) {
        return BT_SUCCESS;
    }
    door_motor_on(robot);
    return BT_RUNNING;
}
```

If there is no sensor to ask, keep a flag in your context:

```c
static bt_status_t send_hello(void *ctx)
{
    robot_t *robot = ctx;
    if (!robot->hello_sent) {
        radio_send(robot, "hello");
        robot->hello_sent = 1;
    }
    return BT_SUCCESS;
}
```

**Switch outputs off yourself.** The tree does not tell a task that it stopped
ticking it. The simplest pattern has three steps:

1. Clear the outputs in your context before each tick.
2. Let the tasks set the outputs that they need.
3. Apply the outputs after the tick.

If the tree stops a branch, its outputs then go off. See
[vacuum.c](../examples/vacuum.c).

## Decorators

`BT_INVERT`, `BT_ALWAYS_SUCCEED`, `BT_ALWAYS_FAIL` and `BT_UNTIL_FAIL` change
the result of a child. If the child returns running, these nodes also return
running.

`BT_DECORATOR` calls your function, which decides whether to tick the child.

A decorator function does not know which node called it. If two nodes use the
same function, they share the state that the function keeps in the context.

### Time limit

```c
static bt_status_t with_timeout(bt_t *bt, const bt_node_t *child)
{
    robot_t *robot = bt->ctx;
    bt_status_t status;

    /* start the clock again if the previous tick did not come this way */
    if (robot->last_seen != robot->tick - 1) {
        robot->started_ms = millis();
    }
    robot->last_seen = robot->tick;

    if (millis() - robot->started_ms >= 5000) {
        return BT_FAILURE;
    }
    status = bt_node_tick(bt, child);
    if (status != BT_RUNNING) {
        robot->last_seen = 0;
    }
    return status;
}
```

Start `robot->tick` at 2. Add 1 to it before each `bt_tick()` call. After the
limit, the node returns failure on each tick that reaches it. If one tick does
not reach it, the clock starts again.

## Random choice

`BT_RANDOM` selects one child and keeps it while that child returns running.

```c
static void start(bt_t *tree, const bt_node_t *root, robot_t *robot)
{
    bt_init(tree, root, robot);
    tree->rand = hardware_random; /* or: bt_seed(tree, some_boot_value); */
}
```

Without one of these two lines the order is the same after every boot.

The node stores the running child. Two `bt_t` instances that share a random
node change each other's choice. Give each instance its own random node.

## Using a tree from another file

The macros declare `static` nodes. Publish the root with a pointer:

```c
static bt_status_t idle(void *ctx) { (void)ctx; return BT_SUCCESS; }
BT_TASK(idle_task, idle);

const bt_node_t *const robot_tree = &idle_task;
```

## Adding the library to a project

Copy `include/bt.h` and `src/bt.c` into your project. No configuration is
necessary.

- `BT_UNTIL_FAIL_MAX` changes the default limit. Set it as a compiler flag, so
  that every file sees the same value: `-DBT_UNTIL_FAIL_MAX=4`.
- **C++ and Arduino:** use C++11 or newer. Keep `bt.c` as a `.c` file. In C++, a
  task must cast the context: `static_cast<robot_t *>(ctx)`. For Arduino, put
  the two files next to the sketch or in the `src/` folder of a library.

The library builds for Cortex-M0+, and its tests run on a desktop. No one ran it
on a board yet.

## Common mistakes

| Mistake | Result | Instead |
|---|---|---|
| a delay inside a task | the tree stops | return `BT_RUNNING` |
| a one-time action with no check | the action repeats on every tick | check a sensor or a flag |
| waiting for a stop message from the tree | outputs stay on | clear the outputs before each tick |
| an early child of a priority always returns running | later branches never run | put a condition before it, or a time limit |
| no seed for `BT_RANDOM` | same order every boot | `bt_seed()` or `tree.rand` |
| ticks from an interrupt and from the main loop | damaged state | tick from one place only |
