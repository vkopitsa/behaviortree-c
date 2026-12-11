/* A task that stays RUNNING for several ticks. */
#include <stdio.h>
#include "bt.h"

typedef struct {
    const char *name;
    int count;
} dog_t;

static bt_status_t bark(void *ctx)
{
    printf("%s barks!\n", ((dog_t *)ctx)->name);
    return BT_SUCCESS;
}

static bt_status_t walk_to_tree(void *ctx)
{
    dog_t *dog = ctx;
    printf("%s is walking to the tree\n", dog->name);
    return ++dog->count >= 3 ? BT_SUCCESS : BT_RUNNING;
}

BT_TASK(bark_task, bark);
BT_TASK(walk_task, walk_to_tree);
BT_SEQUENCE(root, &bark_task, &walk_task);

int main(void)
{
    dog_t dog = { "Frank", 0 };
    bt_t tree;
    int i;

    bt_init(&tree, &root, &dog);
    for (i = 1; i <= 5; i++) {
        printf("-- tick %d --\n", i);
        if (bt_tick(&tree) == BT_SUCCESS) {
            break;
        }
    }
    return 0;
}
