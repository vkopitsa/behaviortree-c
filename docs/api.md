# API reference

[`include/bt.h`](../include/bt.h) declares all types, functions and macros.

## Types

| Type | Meaning |
|---|---|
| `bt_status_t` | `BT_SUCCESS`, `BT_FAILURE`, `BT_RUNNING` |
| `bt_node_t` | one node, read-only |
| `bt_t` | one tree instance: `root`, `ctx`, `rand`, `seed` |
| `bt_task_fn` | `bt_status_t fn(void *ctx)` |
| `bt_decorator_fn` | `bt_status_t fn(bt_t *bt, const bt_node_t *child)` |
| `bt_rand_fn` | `uint32_t fn(void)` |

## Functions

| Function | What it does |
|---|---|
| `void bt_init(bt_t *bt, const bt_node_t *root, void *ctx)` | prepares an instance, clears `rand` and sets the default seed |
| `void bt_seed(bt_t *bt, uint32_t seed)` | sets the seed of the built-in generator. The value 0 selects the default seed. |
| `bt_status_t bt_tick(bt_t *bt)` | runs the tree once from the root |
| `bt_status_t bt_node_tick(bt_t *bt, const bt_node_t *node)` | runs one node. Use it in custom decorators. |
| `void bt_reset(const bt_node_t *node)` | clears the running child of each random node at or below `node` |

A `NULL` node or a `NULL` task function gives `BT_FAILURE`.

`bt_reset()` does not change your context.

## Macros

Each macro declares `static const bt_node_t name`. Pass the children as
pointers. A node may have up to 255 children. The same node may appear in
several places. For random nodes, see the [guide](guide.md#random-choice).

| Macro | Children | Result |
|---|---|---|
| `BT_TASK(name, fn)` | none | what `fn` returns |
| `BT_SEQUENCE(name, ...)` | 1 to 255 | first result that is not success, else success |
| `BT_PRIORITY(name, ...)` | 1 to 255 | first result that is not failure, else failure |
| `BT_RANDOM(name, ...)` | 1 to 255 | result of the chosen child |
| `BT_INVERT(name, child)` | 1 | success and failure swapped |
| `BT_ALWAYS_SUCCEED(name, child)` | 1 | success, or running |
| `BT_ALWAYS_FAIL(name, child)` | 1 | failure, or running |
| `BT_UNTIL_FAIL(name, child)` | 1 | see below |
| `BT_UNTIL_FAIL_N(name, n, child)` | 1 | see below |
| `BT_DECORATOR(name, fn, child)` | 1 | what `fn` returns |

### Until fail

In one tick, the node runs the child again while the child succeeds. The limit
is `n` runs. The default limit is `BT_UNTIL_FAIL_MAX`, which is 16.

| The child returns | The node returns |
|---|---|
| failure | success |
| running | running |
| success `n` times | running |

If `n` is 1, the child runs one time in each tick. If `n` is 0, the node uses
the default limit.
