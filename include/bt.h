/*
 * behaviortree-c: a small behaviour tree for microcontrollers.
 * C99, no heap, no libc calls. Port of github.com/vkopitsa/behaviortree-go.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef BT_H
#define BT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Iterations of an until-fail node in one tick, when the node sets no limit. */
#ifndef BT_UNTIL_FAIL_MAX
#define BT_UNTIL_FAIL_MAX 16
#endif

typedef enum {
    BT_SUCCESS,
    BT_FAILURE,
    BT_RUNNING
} bt_status_t;

typedef enum {
    BT_TYPE_TASK,
    BT_TYPE_SEQUENCE,
    BT_TYPE_PRIORITY,
    BT_TYPE_RANDOM,
    BT_TYPE_INVERT,
    BT_TYPE_ALWAYS_SUCCEED,
    BT_TYPE_ALWAYS_FAIL,
    BT_TYPE_UNTIL_FAIL,
    BT_TYPE_DECORATOR
} bt_type_t;

typedef struct bt_node bt_node_t;
typedef struct bt bt_t;

/* A leaf: does the work and reports the result. */
typedef bt_status_t (*bt_task_fn)(void *ctx);

/* A custom decorator: decides if and when to call bt_node_tick(bt, child). */
typedef bt_status_t (*bt_decorator_fn)(bt_t *bt, const bt_node_t *child);

/* A source of random numbers, for example a hardware RNG. */
typedef uint32_t (*bt_rand_fn)(void);

/* What a node runs; which member is used depends on the node type. */
union bt_data {
    bt_task_fn task;
    bt_decorator_fn decorator;
    uint8_t *running; /* random: running child index + 1, 0 = none */
#ifdef __cplusplus
    /* C++ before C++20 has no designated initializers */
    constexpr bt_data(bt_task_fn f) : task(f) {}
    constexpr bt_data(bt_decorator_fn f) : decorator(f) {}
    constexpr bt_data(uint8_t *p) : running(p) {}
#endif
};

/* Nodes are never written to, so they can live in flash. */
struct bt_node {
    uint8_t type;   /* bt_type_t */
    uint8_t count;  /* number of children */
    uint16_t limit; /* until-fail: iterations per tick, 0 = BT_UNTIL_FAIL_MAX */
    const bt_node_t *const *children;
    union bt_data u;
};

/* One tree instance, in RAM. */
struct bt {
    const bt_node_t *root;
    void *ctx;       /* your data, passed to every task */
    bt_rand_fn rand; /* NULL = built-in xorshift32 */
    uint32_t seed;   /* state of the built-in generator */
};

void bt_init(bt_t *bt, const bt_node_t *root, void *ctx);

/* Seeds the built-in generator. Use something that differs between boots. */
void bt_seed(bt_t *bt, uint32_t seed);

/* Runs the tree once, from the root. */
bt_status_t bt_tick(bt_t *bt);

/* Runs one node. For use inside custom decorators. */
bt_status_t bt_node_tick(bt_t *bt, const bt_node_t *node);

/* Makes every random node below `node` forget its running child. */
void bt_reset(const bt_node_t *node);

/*
 * Definition macros. Each one declares `static const bt_node_t name`.
 * Children are given as pointers: BT_SEQUENCE(root, &a, &b);
 */
#ifdef __cplusplus
#define BT_DATA_(member, type, value) bt_data(static_cast<type>(value))
#else
#define BT_DATA_(member, type, value) { .member = (value) }
#endif

#define BT_TASK(name, fn)                                                    \
    static const bt_node_t name = {                                          \
        BT_TYPE_TASK, 0, 0, NULL, BT_DATA_(task, bt_task_fn, fn) }

#define BT_CHILDREN_(name, ...) \
    static const bt_node_t *const name##_children[] = { __VA_ARGS__ }

/* Number of children; fails to compile above 255. */
#define BT_COUNT_(a)                                                         \
    ((uint8_t)(sizeof(a) / sizeof((a)[0]) +                                  \
               0 * sizeof(char[sizeof(a) / sizeof((a)[0]) <= 255 ? 1 : -1])))

#define BT_NODE_(name, type_, limit, member, type, value)                    \
    static const bt_node_t name = {                                          \
        (type_), BT_COUNT_(name##_children), (limit), name##_children,       \
        BT_DATA_(member, type, value) }

#define BT_SEQUENCE(name, ...) \
    BT_CHILDREN_(name, __VA_ARGS__); \
    BT_NODE_(name, BT_TYPE_SEQUENCE, 0, task, bt_task_fn, NULL)

#define BT_PRIORITY(name, ...) \
    BT_CHILDREN_(name, __VA_ARGS__); \
    BT_NODE_(name, BT_TYPE_PRIORITY, 0, task, bt_task_fn, NULL)

#define BT_RANDOM(name, ...) \
    static uint8_t name##_running; \
    BT_CHILDREN_(name, __VA_ARGS__); \
    BT_NODE_(name, BT_TYPE_RANDOM, 0, running, uint8_t *, &name##_running)

#define BT_INVERT(name, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_INVERT, 0, task, bt_task_fn, NULL)

#define BT_ALWAYS_SUCCEED(name, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_ALWAYS_SUCCEED, 0, task, bt_task_fn, NULL)

#define BT_ALWAYS_FAIL(name, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_ALWAYS_FAIL, 0, task, bt_task_fn, NULL)

#define BT_UNTIL_FAIL(name, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_UNTIL_FAIL, 0, task, bt_task_fn, NULL)

#define BT_UNTIL_FAIL_N(name, limit, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_UNTIL_FAIL, (limit), task, bt_task_fn, NULL)

#define BT_DECORATOR(name, fn, child) \
    BT_CHILDREN_(name, child); \
    BT_NODE_(name, BT_TYPE_DECORATOR, 0, decorator, bt_decorator_fn, fn)

#ifdef __cplusplus
}
#endif

#endif /* BT_H */
