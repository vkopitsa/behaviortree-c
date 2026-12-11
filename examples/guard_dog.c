/* Sequences, priorities, random choice and decorators in one tree. */
#include <stdio.h>
#include "bt.h"

typedef struct {
    int battery; /* percent */
    int point;   /* next guard point */
    int chase;   /* chase attempts */
    int tick;
} dog_t;

static bt_status_t check_battery(void *ctx)
{
    dog_t *dog = ctx;
    printf("battery %d%%\n", dog->battery);
    return dog->battery >= 20 ? BT_SUCCESS : BT_FAILURE;
}

static bt_status_t recharge(void *ctx)
{
    ((dog_t *)ctx)->battery = 100;
    printf("recharged\n");
    return BT_SUCCESS;
}

static bt_status_t bark(void *ctx)
{
    (void)ctx;
    printf("woof!\n");
    return BT_SUCCESS;
}

static bt_status_t patrol(void *ctx)
{
    static const char *const points[] = { "north", "east", "south", "west" };
    dog_t *dog = ctx;
    printf("patrolling the %s side\n", points[dog->point]);
    dog->point = (dog->point + 1) % 4;
    dog->battery -= 30;
    return BT_SUCCESS;
}

static bt_status_t see_intruder(void *ctx)
{
    /* stands in for a sensor read */
    const dog_t *dog = ctx;
    int seen = dog->chase > 0 || dog->tick % 3 == 0; /* keeps tracking */
    return seen ? BT_SUCCESS : BT_FAILURE;
}

static bt_status_t chase(void *ctx)
{
    dog_t *dog = ctx;
    if (++dog->chase < 2) {
        printf("chasing...\n");
        return BT_RUNNING;
    }
    dog->chase = 0;
    printf("caught the intruder\n");
    return BT_SUCCESS;
}

BT_TASK(check_battery_task, check_battery);
BT_TASK(recharge_task, recharge);
BT_PRIORITY(power, &check_battery_task, &recharge_task);

BT_TASK(see_task, see_intruder);
BT_TASK(chase_task, chase);
BT_SEQUENCE(defend, &see_task, &chase_task);

BT_TASK(patrol_task, patrol);
BT_TASK(bark_task, bark);
BT_RANDOM(idle, &patrol_task, &bark_task);

BT_PRIORITY(guard, &defend, &idle);
BT_SEQUENCE(root, &power, &guard);

int main(void)
{
    dog_t dog = { 100, 0, 0, 0 };
    bt_t tree;

    bt_init(&tree, &root, &dog);
    bt_seed(&tree, 42);
    for (dog.tick = 1; dog.tick <= 10; dog.tick++) {
        printf("-- tick %d --\n", dog.tick);
        (void)bt_tick(&tree);
    }
    return 0;
}
