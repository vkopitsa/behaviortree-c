# Guide

## Words used here

- **Task**: a leaf of the tree. Your function; it checks or does one thing.
- **Node**: any element of the tree: a task, a composite or a decorator.
- **Tick**: one pass through the tree, started by `bt_tick()`.
- **Context**: your own data. The pointer given to `bt_init()` reaches every task.

## Statuses

Every node reports one of three results.

| Status | Meaning |
|---|---|
| `BT_SUCCESS` | done, or the condition is true |
| `BT_FAILURE` | cannot do it, or the condition is false |
| `BT_RUNNING` | started, not finished yet |

## How a tick works

A tick starts at the root every time.

- A **sequence** is "do this, then this". It stops at the first child that
  returns failure or running.
- A **priority** is "do the first thing that works". It stops at the first child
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
tree. Start the work, return `BT_RUNNING`, and check again on the next tick.

**Expect to be called again.** Because each tick starts at the root, a task
that already succeeded is called again while a later one is running. Test the
real state first, so that repeating the call does no harm:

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

**Switch things off yourself.** A task is not told when the tree stops ticking
it. If a motor must stop when another branch takes over, stop it in the first
task of that branch, or use the simplest pattern: clear the outputs in your
context before each tick, let tasks set what they want, and apply them after the
tick. An abandoned branch then switches off by itself, as in
[vacuum.c](../examples/vacuum.c).

## Decorators

`BT_INVERT`, `BT_ALWAYS_SUCCEED`, `BT_ALWAYS_FAIL` and `BT_UNTIL_FAIL` change
how a child's result is read. All of them pass running through.

`BT_DECORATOR` calls your function, which decides whether to tick the child.

A decorator function is not told which node called it, so any state it keeps in
the context is shared by every node that uses that function.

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

Increase `robot->tick` before each `bt_tick()` call, and start it at 2. The
failure lasts as long as the tree keeps coming this way.

## Random choice

`BT_RANDOM` picks one child and stays with it while that child is running.

```c
static void start(bt_t *tree, const bt_node_t *root, robot_t *robot)
{
    bt_init(tree, root, robot);
    tree->rand = hardware_random; /* or: bt_seed(tree, some_boot_value); */
}
```

Without one of these two lines the order is the same after every boot.

The running child is stored with the node. Two `bt_t` instances that share a
random node would disturb each other, so give each instance its own.

## Using a tree from another file

The macros declare `static` nodes. Publish the root with a pointer:

```c
static bt_status_t idle(void *ctx) { (void)ctx; return BT_SUCCESS; }
BT_TASK(idle_task, idle);

const bt_node_t *const robot_tree = &idle_task;
```

## Adding the library to a project

Copy `include/bt.h` and `src/bt.c` into your project. There is nothing to
configure.

- `BT_UNTIL_FAIL_MAX` changes the default limit. Set it as a compiler flag, so
  that every file sees the same value: `-DBT_UNTIL_FAIL_MAX=4`.
- **C++ and Arduino:** C++11 or newer. Keep `bt.c` as a `.c` file. In C++ a
  task must cast the context: `static_cast<robot_t *>(ctx)`. Arduino expects
  both files next to the sketch or in a library's `src/` folder.

The library has been built for Cortex-M0+ and run on a desktop. It has not been
run on a board.

## Common mistakes

| Mistake | Result | Instead |
|---|---|---|
| a delay inside a task | nothing else runs | return `BT_RUNNING` |
| a one-off action with no check | repeated every tick | test a sensor or a flag |
| expecting a stop notice | outputs stay on | switch off in the branch that takes over |
| a task that returns running for ever, early in a priority | later branches never run | put a condition before it, or a time limit |
| no seed for `BT_RANDOM` | same order every boot | `bt_seed()` or `tree.rand` |
| ticking from an interrupt and the main loop | corrupted state | one caller only |
