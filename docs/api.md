# API reference

Everything is declared in [`include/bt.h`](../include/bt.h).

## Types

| Type | Meaning |
|---|---|
| `bt_status_t` | `BT_SUCCESS`, `BT_FAILURE`, `BT_RUNNING` |
| `bt_node_t` | one node; read-only |
| `bt_t` | one tree instance: `root`, `ctx`, `rand`, `seed` |
| `bt_task_fn` | `bt_status_t fn(void *ctx)` |
| `bt_decorator_fn` | `bt_status_t fn(bt_t *bt, const bt_node_t *child)` |
| `bt_rand_fn` | `uint32_t fn(void)` |

## Functions

| Function | What it does |
|---|---|
| `void bt_init(bt_t *bt, const bt_node_t *root, void *ctx)` | prepares an instance; clears `rand` and sets the default seed |
| `void bt_seed(bt_t *bt, uint32_t seed)` | seeds the built-in generator; 0 selects the default |
| `bt_status_t bt_tick(bt_t *bt)` | runs the tree once from the root |
| `bt_status_t bt_node_tick(bt_t *bt, const bt_node_t *node)` | runs one node; for custom decorators |
| `void bt_reset(const bt_node_t *node)` | makes random nodes from `node` down forget their running child |

A `NULL` node or task function gives `BT_FAILURE`.

`bt_reset()` does not touch your context.

## Macros

Each macro declares `static const bt_node_t name`. Children are passed as
pointers. A node may have up to 255 children, and the same node may appear in
several places (but see random nodes in the [guide](guide.md#random-choice)).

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

In one tick the child is repeated while it succeeds, at most `n` times
(`BT_UNTIL_FAIL_MAX`, 16 by default).

| The child returns | The node returns |
|---|---|
| failure | success |
| running | running |
| success `n` times | running |

With `n` set to 1 the child runs once per tick. `n` set to 0 selects the
default.
