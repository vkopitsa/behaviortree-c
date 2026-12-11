/*
 * Robot vacuum cleaner.
 *
 * This example is a large controller with simulated hardware. One pass of the
 * main loop is one tick, approximately 100 ms on a real robot. The program uses
 * two trees. One tree drives the robot. The other tree sends radio messages.
 *
 * behaviour (priority: the first branch that does not fail wins)
 * |-- always fail: status light            runs on every tick, then continues
 * |-- safety:   lifted -> stop             | drop ahead -> reverse
 * |-- recovery: stuck  -> wiggle for a limited time, then ask for help
 * |-- battery:  low    -> go to the dock and charge until almost full
 * |-- bin:      full   -> stop and beep at intervals
 * |-- dirt:     found  -> make a spiral on the spot
 * |-- clean:    bumper -> turn             | no bumper -> drive forward
 *
 * Copy this pattern for real hardware: clear all outputs before each tick, and
 * let the tasks set only the outputs that they need. If the tree stops a branch,
 * its outputs then go off. The library does not need a halt function.
 */
/* Get printf and snprintf. The simulation shows what the robot does. */
#include <stdio.h>
/* Get strcmp and memset. The loop compares status text and clears the outputs. */
#include <string.h>

/* Get the behaviour tree types, functions and macros. */
#include "bt.h"

/* Battery percent that sends the robot home. The reserve lets it reach the dock. */
#define BATTERY_LOW 20
/* Battery percent that ends the charge. A high value prevents many short runs. */
#define BATTERY_DONE 95
/* Ticks of travel to the dock. The simulation uses this in place of navigation. */
#define DOCK_DISTANCE 6
/* Ticks that one spiral lasts. One pass is not enough for a dirty spot. */
#define SPIRAL_TICKS 5
/* Ticks that the robot tries to free itself before it asks for help. */
#define WIGGLE_LIMIT 8
/* Minimum ticks between two beeps. A beep on every tick annoys people. */
#define BEEP_PERIOD 4

/* Radio message types. A small number needs less queue memory than text. */
typedef enum { MSG_LOW_BATTERY, MSG_BIN_FULL, MSG_STUCK, MSG_DOCKED } msg_t;

/* All robot data in one structure. Each task gets a pointer to it. */
typedef struct {
    /* Sensor inputs. */
    /* Sensor flags (0 or 1). The conditions read them to select a branch. */
    int lifted, cliff, bumper, dirt, bin_full, stuck;
    /* Battery charge in percent. It controls the return to the dock. */
    int battery;
    /* Distance to the dock in ticks. The value 0 means "on the dock". */
    int dock_distance;

    /* Output requests of the tree. */
    /* Output requests. Tasks only write requests, so one place can control the hardware. */
    struct {
        /* Wheel commands: -1 is reverse, 0 is stop, 1 is forward. */
        int left, right;
        int fan, beep;                      /* Fan and beeper requests. 0 is off, 1 is on. */
        /* Status text. It tells a person which task controls the robot. */
        const char *what;
    /* End of the outputs. The loop clears this group before each tick. */
    } out;

    /* Data that stays between ticks. */
    /* Tick counter. The decorators use it as a clock, so they need no timer. */
    uint32_t tick;
    /* 1 while the robot returns to charge. It keeps the decision between two limits. */
    int going_home;
    /* Ticks left in the spiral. The dirt sensor signal is too short to use directly. */
    int spiral_left;
    /* 1 after a report. Each problem then sends only one message. */
    int stuck_reported, bin_reported, dock_reported;
    /* Start time and last visit of the wiggle. The time limit needs the two values. */
    uint32_t wiggle_started, wiggle_seen;
    uint32_t last_beep;                     /* Tick of the last beep. The cooldown needs it. */

    /* Radio queue. */
    /* Ring buffer of messages. It has a fixed size, so it needs no heap. */
    msg_t queue[8];
    /* Read position and write position of the ring buffer. */
    uint8_t head, tail;
} vacuum_t;                                 /* End of the robot data. */

/* Put a message in the queue. A task then never waits for the radio. */
static void send_later(vacuum_t *v, msg_t msg)
{                                           /* Start of send_later. */
    /* Calculate the next write position. The position wraps at the end of the buffer. */
    uint8_t next = (uint8_t)((v->tail + 1) % 8);
    /* Continue only if the queue has space. If it is full, drop the message. */
    if (next != v->head) {
        v->queue[v->tail] = msg;            /* Store the message in the free position. */
        /* Move the write position. The message is now ready to send. */
        v->tail = next;
    }                                       /* End of the space check. */
}                                           /* End of send_later. */

/* Set the wheels and the status text together, so that the two always agree. */
static void drive(vacuum_t *v, int left, int right, const char *what)
{                                           /* Start of drive. */
    v->out.left = left;                     /* Request the speed of the left wheel. */
    v->out.right = right;                   /* Request the speed of the right wheel. */
    v->out.what = what;                     /* Record the reason for this movement. */
}                                           /* End of drive. */

/* ---- radio tree -------------------------------------------------------- */

static bt_status_t has_message(void *ctx)   /* Condition: does the queue contain a message? */
{                                           /* Start of has_message. */
    /* Use a const pointer, because a condition must not change data. */
    const vacuum_t *v = ctx;
    /* Succeed if the two positions differ. Different positions mean that a message waits. */
    return v->head != v->tail ? BT_SUCCESS : BT_FAILURE;
}                                           /* End of has_message. */

static bt_status_t send_message(void *ctx)  /* Action: send the oldest message. */
{                                           /* Start of send_message. */
    /* Message texts. Their order must agree with the order in msg_t. */
    static const char *const text[] = {
        "battery low", "bin is full", "I am stuck", "docked" /* One text for each message type. */
    };                                      /* End of the texts. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    /* Print the message. A real robot gives it to the radio driver here. */
    printf("      [radio] %s\n", text[v->queue[v->head]]);
    /* Remove the message from the queue, so that the program sends it only once. */
    v->head = (uint8_t)((v->head + 1) % 8);
    /* Report success. The until-fail node can then try the next message. */
    return BT_SUCCESS;
}                                           /* End of send_message. */

BT_TASK(has_message_task, has_message);     /* Make a tree node from the condition. */
BT_TASK(send_message_task, send_message);   /* Make a tree node from the action. */
/* Send only if a message waits. The sequence fails on an empty queue. */
BT_SEQUENCE(send_one, &has_message_task, &send_message_task);
/* Repeat until the queue is empty. The limit of 2 keeps each tick short. */
BT_UNTIL_FAIL_N(radio, 2, &send_one);

/* ---- conditions -------------------------------------------------------- */

/* Macro for simple conditions. It prevents six copies of the same code. */ \
#define CONDITION(name, expr) \
    static bt_status_t name(void *ctx)      /* Declare a task function with the given name. */ \
    {                                       /* Start of the condition function. */ \
        const vacuum_t *v = ctx;            /* Get the robot data. A condition only reads it. */ \
        return (expr) ? BT_SUCCESS : BT_FAILURE; /* Change the C test into a tree status. */ \
    }                                       /* End of the condition function. */ \
    BT_TASK(name##_task, name)              /* Make a tree node with the name plus "_task". */

/* Is the robot off the floor? Moving wheels can then hurt a person. */
CONDITION(is_lifted, v->lifted);
CONDITION(sees_cliff, v->cliff);            /* Is there a drop ahead? A fall can break the robot. */
/* Is the robot unable to move? This starts the recovery branch. */
CONDITION(is_stuck, v->stuck);
/* Is the robot on the dock? It can charge only there. */
CONDITION(is_docked, v->dock_distance == 0);
/* Is the dust bin full? More cleaning then collects nothing. */
CONDITION(bin_is_full, v->bin_full);
/* Did the robot touch an obstacle? It must then change direction. */
CONDITION(bumper_hit, v->bumper);

static bt_status_t needs_charge(void *ctx)  /* Condition with memory: must the robot charge? */
{                                           /* Start of needs_charge. */
    vacuum_t *v = ctx;                      /* Get the robot data. This condition also writes it. */
    /* The battery is low and the robot is not yet on its way home. */
    if (!v->going_home && v->battery <= BATTERY_LOW) {
        /* Remember the decision, so that a small charge does not cancel it. */
        v->going_home = 1;
        send_later(v, MSG_LOW_BATTERY);     /* Tell the owner why the cleaning stops. */
    /* The battery is full enough and the robot can leave the dock. */
    } else if (v->going_home && v->battery >= BATTERY_DONE) {
        /* Cancel the return. The cleaning branch can run again. */
        v->going_home = 0;
        v->dock_reported = 0;               /* Permit a new "docked" message at the next return. */
    }                                       /* End of the limit checks. */
    /* Succeed while the robot must charge. This selects the battery branch. */
    return v->going_home ? BT_SUCCESS : BT_FAILURE;
}                                           /* End of needs_charge. */

static bt_status_t found_dirt(void *ctx)    /* Condition with memory: is there a spot to clean? */
{                                           /* Start of found_dirt. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    /* New dirt, and no spiral in progress. A second signal must not restart the spiral. */
    if (v->dirt && v->spiral_left == 0) {
        v->spiral_left = SPIRAL_TICKS;      /* Start a spiral of fixed length. */
    }                                       /* End of the new-spot check. */
    /* Succeed while spiral ticks remain, even after the sensor signal stops. */
    return v->spiral_left > 0 ? BT_SUCCESS : BT_FAILURE;
}                                           /* End of found_dirt. */

/* ---- actions ----------------------------------------------------------- */

/* Housekeeping that must run on every tick, also during a fault. */
static bt_status_t status_light(void *ctx)
{                                           /* Start of status_light. */
    /* Get the robot data. A real robot also sets its LED here. */
    vacuum_t *v = ctx;
    if (!v->stuck) {                        /* The robot is free again. */
        /* Permit a new message for the next time that it is stuck. */
        v->stuck_reported = 0;
    }                                       /* End of the stuck check. */
    if (!v->bin_full) {                     /* A person emptied the bin. */
        v->bin_reported = 0;                /* Permit a new message for the next full bin. */
    }                                       /* End of the bin check. */
    /* The parent changes this to failure, so the priority node continues. */
    return BT_SUCCESS;
}                                           /* End of status_light. */

static bt_status_t stop(void *ctx)          /* Action for a lifted robot. */
{                                           /* Start of stop. */
    /* Stop the wheels. The fan stays off, because no task sets it. */
    drive(ctx, 0, 0, "lifted: motors off");
    /* Stay in this branch until the robot is on the floor again. */
    return BT_RUNNING;
}                                           /* End of stop. */

static bt_status_t back_away(void *ctx)     /* Action for a drop ahead. */
{                                           /* Start of back_away. */
    /* Move both wheels in reverse, away from the edge. */
    drive(ctx, -1, -1, "cliff: backing away");
    /* Stay in this branch while the sensor sees the drop. */
    return BT_RUNNING;
}                                           /* End of back_away. */

static bt_status_t reverse(void *ctx)       /* First way to get free. */
{                                           /* Start of reverse. */
    /* Drive back along the path that led to the obstacle. */
    drive(ctx, -1, -1, "stuck: reversing");
    /* Keep this move until the robot is free or the time ends. */
    return BT_RUNNING;
}                                           /* End of reverse. */

static bt_status_t twist_left(void *ctx)    /* Second way to get free. */
{                                           /* Start of twist_left. */
    /* Turn in place to the left. This can release a caught wheel. */
    drive(ctx, -1, 1, "stuck: twisting left");
    /* Keep this move until the robot is free or the time ends. */
    return BT_RUNNING;
}                                           /* End of twist_left. */

static bt_status_t twist_right(void *ctx)   /* Third way to get free. */
{                                           /* Start of twist_right. */
    /* Turn in place to the right, for obstacles that a left turn cannot clear. */
    drive(ctx, 1, -1, "stuck: twisting right");
    /* Keep this move until the robot is free or the time ends. */
    return BT_RUNNING;
}                                           /* End of twist_right. */

static bt_status_t call_for_help(void *ctx) /* Last step of the recovery: a person must help. */
{                                           /* Start of call_for_help. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    if (!v->stuck_reported) {               /* Send the message only one time, not on every tick. */
        send_later(v, MSG_STUCK);           /* Tell the owner that the robot is stuck. */
        v->stuck_reported = 1;              /* Remember that the message is in the queue. */
    }                                       /* End of the report check. */
    /* Stop the wheels. More movement can damage the robot. */
    drive(v, 0, 0, "stuck: waiting for help");
    return BT_RUNNING;                      /* Wait here until the robot is free. */
}                                           /* End of call_for_help. */

static bt_status_t go_to_dock(void *ctx)    /* Action to return for a charge. */
{                                           /* Start of go_to_dock. */
    /* Drive forward. A real robot follows the dock signal here. */
    drive(ctx, 1, 1, "heading to the dock");
    return BT_RUNNING;                      /* The travel takes many ticks. */
}                                           /* End of go_to_dock. */

static bt_status_t charge(void *ctx)        /* Action on the dock. */
{                                           /* Start of charge. */
    /* Keep the wheels stopped, so that the contacts stay connected. */
    drive(ctx, 0, 0, "charging");
    /* Stay here until needs_charge reports a full battery. */
    return BT_RUNNING;
}                                           /* End of charge. */

static bt_status_t report_docked(void *ctx) /* Report the arrival at the dock. */
{                                           /* Start of report_docked. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    if (!v->dock_reported) {                /* Report each arrival only one time. */
        send_later(v, MSG_DOCKED);          /* Tell the owner that the robot is safe on the dock. */
        v->dock_reported = 1;               /* Remember the report until the charge is complete. */
    }                                       /* End of the report check. */
    /* Succeed, so that the sequence continues to the charge task. */
    return BT_SUCCESS;
}                                           /* End of report_docked. */

static bt_status_t wait_for_empty_bin(void *ctx) /* Action for a full bin. */
{                                           /* Start of wait_for_empty_bin. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    if (!v->bin_reported) {                 /* Report each full bin only one time. */
        send_later(v, MSG_BIN_FULL);        /* Ask the owner to empty the bin. */
        v->bin_reported = 1;                /* Remember that the message is in the queue. */
    }                                       /* End of the report check. */
    /* Stop, because cleaning with a full bin has no effect. */
    drive(v, 0, 0, "bin full: waiting");
    return BT_RUNNING;                      /* Wait until the bin sensor clears. */
}                                           /* End of wait_for_empty_bin. */

static bt_status_t beep(void *ctx)          /* Action: one beep. */
{                                           /* Start of beep. */
    /* Request a sound. It lasts for one tick, because the loop clears it. */
    ((vacuum_t *)ctx)->out.beep = 1;
    return BT_SUCCESS;                      /* The beep is complete immediately. */
}                                           /* End of beep. */

static bt_status_t spiral(void *ctx)        /* Action to clean a dirty spot. */
{                                           /* Start of spiral. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    /* Drive one wheel only. A real robot increases the circle to make a spiral. */
    drive(v, 0, 1, "dirt: spiralling");
    v->out.fan = 1;                         /* Run the fan to collect the dirt. */
    /* Count one tick. Report success after the last tick. */
    return --v->spiral_left > 0 ? BT_RUNNING : BT_SUCCESS;
}                                           /* End of spiral. */

static bt_status_t turn_left(void *ctx)     /* One way to leave an obstacle. */
{                                           /* Start of turn_left. */
    /* Turn in place to the left, away from the obstacle. */
    drive(ctx, -1, 1, "bumped: turning left");
    return BT_SUCCESS;                      /* One tick of turn is sufficient in this simulation. */
}                                           /* End of turn_left. */

static bt_status_t turn_right(void *ctx)    /* The other way to leave an obstacle. */
{                                           /* Start of turn_right. */
    /* Turn in place to the right. Two directions help the robot to leave corners. */
    drive(ctx, 1, -1, "bumped: turning right");
    return BT_SUCCESS;                      /* One tick of turn is sufficient in this simulation. */
}                                           /* End of turn_right. */

/* Default action when no other branch needs the robot. */
static bt_status_t drive_on(void *ctx)
{                                           /* Start of drive_on. */
    vacuum_t *v = ctx;                      /* Get the robot data. */
    drive(v, 1, 1, "cleaning");             /* Drive forward to cover new floor. */
    v->out.fan = 1;                         /* Run the fan while the robot cleans. */
    /* This task never completes. Cleaning continues until another branch takes control. */
    return BT_RUNNING;
}                                           /* End of drive_on. */

/* ---- decorators -------------------------------------------------------- */

/* Decorator that limits the time of its child. */
static bt_status_t time_limit(bt_t *bt, const bt_node_t *child)
{                                           /* Start of time_limit. */
    vacuum_t *v = bt->ctx;                  /* Get the robot data from the tree. */

    /* A gap in the visits means that this is a new attempt. */
    if (v->wiggle_seen != v->tick - 1) {
        v->wiggle_started = v->tick;        /* Record the start of the new attempt. */
    }                                       /* End of the gap check. */
    /* Record this visit, so that the next tick can find a gap. */
    v->wiggle_seen = v->tick;

    if (v->tick - v->wiggle_started >= WIGGLE_LIMIT) { /* Is the time for this attempt used up? */
        /* Fail, so that the priority node tries the call for help. */
        return BT_FAILURE;
    }                                       /* End of the time check. */
    /* There is still time. Run the child and return its status. */
    return bt_node_tick(bt, child);
}                                           /* End of time_limit. */

/* Decorator that limits how frequently its child runs. */
static bt_status_t cooldown(bt_t *bt, const bt_node_t *child)
{                                           /* Start of cooldown. */
    vacuum_t *v = bt->ctx;                  /* Get the robot data from the tree. */

    if (v->tick - v->last_beep < BEEP_PERIOD) { /* Is the last beep too recent? */
        return BT_FAILURE;                  /* Do not run the child now. */
    }                                       /* End of the recent-beep check. */
    v->last_beep = v->tick;                 /* Record the time of this run. */
    return bt_node_tick(bt, child);         /* Run the child and return its status. */
}                                           /* End of cooldown. */

/* ---- behaviour tree ---------------------------------------------------- */

BT_TASK(status_light_task, status_light);   /* Node for the status light. */
/* Always fail. A success here prevents all lower branches. */
BT_ALWAYS_FAIL(housekeeping, &status_light_task);

/* Safety comes before all other work. */
BT_TASK(stop_task, stop);                   /* Node to stop the motors. */
BT_TASK(back_away_task, back_away);         /* Node to move away from a drop. */
BT_SEQUENCE(when_lifted, &is_lifted_task, &stop_task); /* Stop only if a person lifted the robot. */
/* Reverse only if there is a drop ahead. */
BT_SEQUENCE(at_cliff, &sees_cliff_task, &back_away_task);

/* The stuck branch and the bin branch use one beeper and one cooldown. */
BT_TASK(beep_task, beep);                   /* Node for one beep. */
BT_DECORATOR(rare_beep, cooldown, &beep_task); /* Apply the cooldown to the beep. */
/* A skipped beep must not stop the sequence that contains it. */
BT_ALWAYS_SUCCEED(maybe_beep, &rare_beep);

/* Recovery. */
BT_TASK(reverse_task, reverse);             /* Node for the reverse move. */
BT_TASK(twist_left_task, twist_left);       /* Node for the left twist. */
BT_TASK(twist_right_task, twist_right);     /* Node for the right twist. */
/* Select one move at random. The same move does not solve every trap. */
BT_RANDOM(wiggle, &reverse_task, &twist_left_task, &twist_right_task);
/* Stop the random moves after the time limit. */
BT_DECORATOR(wiggle_for_a_while, time_limit, &wiggle);
BT_TASK(help_task, call_for_help);          /* Node to ask a person for help. */
BT_SEQUENCE(ask_for_help, &maybe_beep, &help_task); /* Beep, then wait for help. */
/* Try to get free first. Ask for help only if that fails. */
BT_PRIORITY(get_free, &wiggle_for_a_while, &ask_for_help);
BT_SEQUENCE(recovery, &is_stuck_task, &get_free); /* Do the recovery only if the robot is stuck. */

/* Battery. */
BT_TASK(needs_charge_task, needs_charge);   /* Node for the charge decision. */
BT_TASK(go_to_dock_task, go_to_dock);       /* Node for the travel to the dock. */
BT_TASK(charge_task, charge);               /* Node for the charge. */
BT_TASK(report_docked_task, report_docked); /* Node for the arrival message. */
BT_INVERT(not_docked, &is_docked_task);     /* True while the robot is away from the dock. */
/* Drive only if the robot is not on the dock. */
BT_SEQUENCE(travel, &not_docked, &go_to_dock_task);
/* If the robot is on the dock, report it and charge. */
BT_SEQUENCE(on_dock, &report_docked_task, &charge_task);
/* Travel first. When travel is not necessary, use the dock. */
BT_PRIORITY(dock_and_charge, &travel, &on_dock);
/* Do all of this only while the robot must charge. */
BT_SEQUENCE(battery, &needs_charge_task, &dock_and_charge);

/* Dust bin. */
BT_TASK(wait_for_empty_bin_task, wait_for_empty_bin); /* Node to wait with a full bin. */
/* If the bin is full, beep when the cooldown permits, then wait. */
BT_SEQUENCE(bin, &bin_is_full_task, &maybe_beep, &wait_for_empty_bin_task);

/* Dirt spot. */
BT_TASK(found_dirt_task, found_dirt);       /* Node for the dirt condition. */
BT_TASK(spiral_task, spiral);               /* Node for the spiral. */
BT_SEQUENCE(spot, &found_dirt_task, &spiral_task); /* Spiral only if there is a spot to clean. */

/* Normal cleaning. */
BT_TASK(turn_left_task, turn_left);         /* Node for the left turn. */
BT_TASK(turn_right_task, turn_right);       /* Node for the right turn. */
BT_TASK(drive_on_task, drive_on);           /* Node for forward cleaning. */
/* Turn at random, so that the robot does not repeat one path. */
BT_RANDOM(turn_away, &turn_left_task, &turn_right_task);
BT_SEQUENCE(bounce, &bumper_hit_task, &turn_away); /* Turn only after a bumper hit. */
/* Turn after a hit. If there is no hit, drive forward. */
BT_PRIORITY(clean, &bounce, &drive_on_task);

/* Root. The order is the priority: safety is first and cleaning is last. */
BT_PRIORITY(behaviour, &housekeeping, &when_lifted, &at_cliff, &recovery,
            /* Each lower branch runs only if all branches above it fail. */
            &battery, &bin, &spot, &clean);

/* ---- simulation -------------------------------------------------------- */

/* Scripted events replace the real sensors. */
static void read_sensors(vacuum_t *v)       /* Simulation only: set the sensors for this tick. */
{                                           /* Start of read_sensors. */
    uint32_t t = v->tick;                   /* Make a short name for the tick number. */

    v->bumper = t == 5 || t == 52;          /* Two bumps, to show the random turn. */
    v->cliff = t == 9 || t == 10;           /* A drop for two ticks, to show the safety branch. */
    /* One dirt pulse, to show that the spiral has memory. */
    v->dirt = t == 13;
    /* A person lifts the robot while it makes the spiral. */
    v->lifted = t >= 16 && t <= 17;
    v->stuck = (t >= 21 && t <= 24)         /* A first trap. The robot frees itself. */
               /* A second trap, longer than the time limit. The robot asks for help. */
               || (t >= 28 && t <= 41);
    /* The bin is full during a charge, to show the order of the priorities. */
    v->bin_full = t >= 62 && t <= 70;
}                                           /* End of read_sensors. */

/* The effect of the outputs on the world. */
/* Simulation only: change the battery and the position from the outputs. */
static void move_world(vacuum_t *v)
{                                           /* Start of move_world. */
    /* The robot moves if one of the wheels turns. */
    int moving = v->out.left != 0 || v->out.right != 0;

    if (v->dock_distance == 0 && !moving) { /* A robot that stands on the dock gets a charge. */
        v->battery += 10;                   /* Add 10 percent for each tick. */
        if (v->battery > 100) {             /* Is the value more than a full battery? */
            v->battery = 100;               /* Keep the value at 100 percent. */
        }                                   /* End of the limit check. */
        return;                             /* A charge tick uses no energy for movement. */
    }                                       /* End of the dock case. */
    if (moving) {                           /* Movement uses energy. */
        v->battery -= 1;                    /* Use 1 percent for each tick of movement. */
        /* Only forward travel on the way home brings the robot nearer to the dock. */
        if (v->going_home && v->out.left == 1 && v->out.right == 1) {
            v->dock_distance--;             /* One tick nearer. */
        /* Any movement during a cleaning run leaves the dock area. */
        } else if (!v->going_home) {
            v->dock_distance = DOCK_DISTANCE; /* The next return needs the full travel distance. */
        }                                   /* End of the position update. */
    }                                       /* End of the movement case. */
}                                           /* End of move_world. */

/* Program entry. Firmware has the same parts: setup, then a loop. */
int main(void)
{                                           /* Start of main. */
    /* Static data is zero at start and does not use the stack. */
    static vacuum_t v;
    /* Two trees. The radio continues, whatever the behaviour tree does. */
    bt_t brain, radio_tree;
    /* Last printed status. It prevents a line for each tick. */
    char last[64] = "";

    v.battery = 60;                         /* Start with a battery that is partly used. */
    v.dock_distance = DOCK_DISTANCE;        /* Start away from the dock. */

    bt_init(&brain, &behaviour, &v);        /* Connect the behaviour tree to the robot data. */
    /* Fixed seed, so that each run is the same. Use a hardware value on a robot. */
    bt_seed(&brain, 7);
    bt_init(&radio_tree, &radio, &v);       /* Connect the radio tree to the same data. */

    /* The main loop. Start at 2, so that 0 never looks like a visit in the last tick. */
    for (v.tick = 2; v.tick <= 85; v.tick++) {
        read_sensors(&v);                   /* First, read the world. */
        /* Clear all outputs. An abandoned task then cannot leave a motor on. */
        memset(&v.out, 0, sizeof(v.out));

        if (!v.stuck) {                     /* The robot is not stuck. */
            /* Forget the old wiggle move, so that the next trap gets a new selection. */
            bt_reset(&wiggle);
        }                                   /* End of the reset. */
        (void)bt_tick(&brain);              /* Decide what the robot does in this tick. */

        move_world(&v);                     /* Apply the outputs. Firmware sets the motors here. */

        /* Print only a new status or a beep. */
        if (v.out.what != NULL && (strcmp(v.out.what, last) != 0 || v.out.beep)) {
            /* Format of one log line. */
            printf("t=%-3u battery %3d%%  wheels %2d %2d  fan %d  %s%s\n",
                   /* Time, battery and wheels. */
                   (unsigned)v.tick, v.battery, v.out.left, v.out.right,
                   /* Fan, status text and beep mark. */
                   v.out.fan, v.out.what, v.out.beep ? "  *beep*" : "");
            /* Remember the printed status for the next comparison. */
            snprintf(last, sizeof(last), "%s", v.out.what);
        }                                   /* End of the print check. */
        /* Send messages after the log line, so that the cause shows first. */
        (void)bt_tick(&radio_tree);
    }                                       /* End of the main loop. */
    return 0;                               /* Report a normal exit to the host system. */
}                                           /* End of main. */
