/*
 * Robot vacuum cleaner.
 *
 * A larger, realistic controller with simulated hardware. One loop pass is one
 * "control period" (think 100 ms). Two trees run side by side: one sends queued
 * radio messages, one drives the robot.
 *
 * behaviour (priority: the first branch that does not fail wins)
 * |-- always fail: status light            runs every tick, then falls through
 * |-- safety:   lifted -> stop             | cliff -> back away
 * |-- recovery: stuck  -> wiggle free for a limited time, else beep for help
 * |-- battery:  low    -> find the dock and charge until nearly full
 * |-- bin:      full   -> stop, beep now and then
 * |-- dirt:     found  -> spiral over the spot
 * |-- clean:    bumper -> turn             | otherwise drive on
 *
 * The pattern to copy: clear all outputs before each tick and let the tasks
 * set what they want. A branch that is abandoned then switches off by itself,
 * with no halt callback.
 */
#include <stdio.h>
#include <string.h>

#include "bt.h"

#define BATTERY_LOW 20   /* percent: go home */
#define BATTERY_DONE 95  /* percent: leave the dock */
#define DOCK_DISTANCE 6  /* ticks of driving to reach the dock */
#define SPIRAL_TICKS 5
#define WIGGLE_LIMIT 8   /* ticks before asking for help */
#define BEEP_PERIOD 4

typedef enum { MSG_LOW_BATTERY, MSG_BIN_FULL, MSG_STUCK, MSG_DOCKED } msg_t;

typedef struct {
    /* what the sensors say */
    int lifted, cliff, bumper, dirt, bin_full, stuck;
    int battery;       /* percent */
    int dock_distance; /* 0 = on the dock */

    /* what the tree wants the hardware to do; cleared before every tick */
    struct {
        int left, right; /* wheels: -1, 0, 1 */
        int fan, beep;
        const char *what;
    } out;

    /* memory between ticks */
    uint32_t tick;
    int going_home;
    int spiral_left;
    int stuck_reported, bin_reported, dock_reported;
    uint32_t wiggle_started, wiggle_seen;
    uint32_t last_beep;

    /* radio queue */
    msg_t queue[8];
    uint8_t head, tail;
} vacuum_t;

static void send_later(vacuum_t *v, msg_t msg)
{
    uint8_t next = (uint8_t)((v->tail + 1) % 8);
    if (next != v->head) { /* drop the message when the queue is full */
        v->queue[v->tail] = msg;
        v->tail = next;
    }
}

static void drive(vacuum_t *v, int left, int right, const char *what)
{
    v->out.left = left;
    v->out.right = right;
    v->out.what = what;
}

/* ---- radio tree -------------------------------------------------------- */

static bt_status_t has_message(void *ctx)
{
    const vacuum_t *v = ctx;
    return v->head != v->tail ? BT_SUCCESS : BT_FAILURE;
}

static bt_status_t send_message(void *ctx)
{
    static const char *const text[] = {
        "battery low", "bin is full", "I am stuck", "docked"
    };
    vacuum_t *v = ctx;
    printf("      [radio] %s\n", text[v->queue[v->head]]);
    v->head = (uint8_t)((v->head + 1) % 8);
    return BT_SUCCESS;
}

BT_TASK(has_message_task, has_message);
BT_TASK(send_message_task, send_message);
BT_SEQUENCE(send_one, &has_message_task, &send_message_task);
/* empty the queue, but never more than two messages per tick */
BT_UNTIL_FAIL_N(radio, 2, &send_one);

/* ---- conditions -------------------------------------------------------- */

#define CONDITION(name, expr)                      \
    static bt_status_t name(void *ctx)             \
    {                                              \
        const vacuum_t *v = ctx;                   \
        return (expr) ? BT_SUCCESS : BT_FAILURE;   \
    }                                              \
    BT_TASK(name##_task, name)

CONDITION(is_lifted, v->lifted);
CONDITION(sees_cliff, v->cliff);
CONDITION(is_stuck, v->stuck);
CONDITION(is_docked, v->dock_distance == 0);
CONDITION(bin_is_full, v->bin_full);
CONDITION(bumper_hit, v->bumper);

/* hysteresis: start going home when low, keep going until nearly full */
static bt_status_t needs_charge(void *ctx)
{
    vacuum_t *v = ctx;
    if (!v->going_home && v->battery <= BATTERY_LOW) {
        v->going_home = 1;
        send_later(v, MSG_LOW_BATTERY);
    } else if (v->going_home && v->battery >= BATTERY_DONE) {
        v->going_home = 0;
        v->dock_reported = 0;
    }
    return v->going_home ? BT_SUCCESS : BT_FAILURE;
}

/* the dirt sensor only pulses, so remember that a spot needs work */
static bt_status_t found_dirt(void *ctx)
{
    vacuum_t *v = ctx;
    if (v->dirt && v->spiral_left == 0) {
        v->spiral_left = SPIRAL_TICKS;
    }
    return v->spiral_left > 0 ? BT_SUCCESS : BT_FAILURE;
}

/* ---- actions ----------------------------------------------------------- */

static bt_status_t status_light(void *ctx)
{
    vacuum_t *v = ctx;
    /* forget one-off reports once the problem is gone */
    if (!v->stuck) {
        v->stuck_reported = 0;
    }
    if (!v->bin_full) {
        v->bin_reported = 0;
    }
    return BT_SUCCESS;
}

static bt_status_t stop(void *ctx)
{
    drive(ctx, 0, 0, "lifted: motors off");
    return BT_RUNNING;
}

static bt_status_t back_away(void *ctx)
{
    drive(ctx, -1, -1, "cliff: backing away");
    return BT_RUNNING;
}

static bt_status_t reverse(void *ctx)
{
    drive(ctx, -1, -1, "stuck: reversing");
    return BT_RUNNING;
}

static bt_status_t twist_left(void *ctx)
{
    drive(ctx, -1, 1, "stuck: twisting left");
    return BT_RUNNING;
}

static bt_status_t twist_right(void *ctx)
{
    drive(ctx, 1, -1, "stuck: twisting right");
    return BT_RUNNING;
}

static bt_status_t call_for_help(void *ctx)
{
    vacuum_t *v = ctx;
    if (!v->stuck_reported) {
        send_later(v, MSG_STUCK);
        v->stuck_reported = 1;
    }
    drive(v, 0, 0, "stuck: waiting for help");
    return BT_RUNNING;
}

static bt_status_t go_to_dock(void *ctx)
{
    drive(ctx, 1, 1, "heading to the dock");
    return BT_RUNNING;
}

static bt_status_t charge(void *ctx)
{
    drive(ctx, 0, 0, "charging");
    return BT_RUNNING;
}

static bt_status_t report_docked(void *ctx)
{
    vacuum_t *v = ctx;
    if (!v->dock_reported) {
        send_later(v, MSG_DOCKED);
        v->dock_reported = 1;
    }
    return BT_SUCCESS;
}

static bt_status_t wait_for_empty_bin(void *ctx)
{
    vacuum_t *v = ctx;
    if (!v->bin_reported) {
        send_later(v, MSG_BIN_FULL);
        v->bin_reported = 1;
    }
    drive(v, 0, 0, "bin full: waiting");
    return BT_RUNNING;
}

static bt_status_t beep(void *ctx)
{
    ((vacuum_t *)ctx)->out.beep = 1;
    return BT_SUCCESS;
}

static bt_status_t spiral(void *ctx)
{
    vacuum_t *v = ctx;
    drive(v, 0, 1, "dirt: spiralling");
    v->out.fan = 1;
    return --v->spiral_left > 0 ? BT_RUNNING : BT_SUCCESS;
}

static bt_status_t turn_left(void *ctx)
{
    drive(ctx, -1, 1, "bumped: turning left");
    return BT_SUCCESS;
}

static bt_status_t turn_right(void *ctx)
{
    drive(ctx, 1, -1, "bumped: turning right");
    return BT_SUCCESS;
}

static bt_status_t drive_on(void *ctx)
{
    vacuum_t *v = ctx;
    drive(v, 1, 1, "cleaning");
    v->out.fan = 1;
    return BT_RUNNING;
}

/* ---- decorators -------------------------------------------------------- */

/* Fails once the child has been tried for WIGGLE_LIMIT ticks in a row. */
static bt_status_t time_limit(bt_t *bt, const bt_node_t *child)
{
    vacuum_t *v = bt->ctx;

    if (v->wiggle_seen != v->tick - 1) { /* we were elsewhere: start over */
        v->wiggle_started = v->tick;
    }
    v->wiggle_seen = v->tick;

    if (v->tick - v->wiggle_started >= WIGGLE_LIMIT) {
        return BT_FAILURE;
    }
    return bt_node_tick(bt, child);
}

/* Lets the child run at most once every BEEP_PERIOD ticks. */
static bt_status_t cooldown(bt_t *bt, const bt_node_t *child)
{
    vacuum_t *v = bt->ctx;

    if (v->tick - v->last_beep < BEEP_PERIOD) {
        return BT_FAILURE;
    }
    v->last_beep = v->tick;
    return bt_node_tick(bt, child);
}

/* ---- behaviour tree ---------------------------------------------------- */

BT_TASK(status_light_task, status_light);
BT_ALWAYS_FAIL(housekeeping, &status_light_task);

/* safety */
BT_TASK(stop_task, stop);
BT_TASK(back_away_task, back_away);
BT_SEQUENCE(when_lifted, &is_lifted_task, &stop_task);
BT_SEQUENCE(at_cliff, &sees_cliff_task, &back_away_task);

/* one beeper and one cooldown, shared by the stuck and bin branches */
BT_TASK(beep_task, beep);
BT_DECORATOR(rare_beep, cooldown, &beep_task);
BT_ALWAYS_SUCCEED(maybe_beep, &rare_beep);

/* recovery: one random move, kept until it works or time runs out */
BT_TASK(reverse_task, reverse);
BT_TASK(twist_left_task, twist_left);
BT_TASK(twist_right_task, twist_right);
BT_RANDOM(wiggle, &reverse_task, &twist_left_task, &twist_right_task);
BT_DECORATOR(wiggle_for_a_while, time_limit, &wiggle);
BT_TASK(help_task, call_for_help);
BT_SEQUENCE(ask_for_help, &maybe_beep, &help_task);
BT_PRIORITY(get_free, &wiggle_for_a_while, &ask_for_help);
BT_SEQUENCE(recovery, &is_stuck_task, &get_free);

/* battery */
BT_TASK(needs_charge_task, needs_charge);
BT_TASK(go_to_dock_task, go_to_dock);
BT_TASK(charge_task, charge);
BT_TASK(report_docked_task, report_docked);
BT_INVERT(not_docked, &is_docked_task);
BT_SEQUENCE(travel, &not_docked, &go_to_dock_task);
BT_SEQUENCE(on_dock, &report_docked_task, &charge_task);
BT_PRIORITY(dock_and_charge, &travel, &on_dock);
BT_SEQUENCE(battery, &needs_charge_task, &dock_and_charge);

/* dust bin: the beep is optional, the waiting is not */
BT_TASK(wait_for_empty_bin_task, wait_for_empty_bin);
BT_SEQUENCE(bin, &bin_is_full_task, &maybe_beep, &wait_for_empty_bin_task);

/* dirt spot */
BT_TASK(found_dirt_task, found_dirt);
BT_TASK(spiral_task, spiral);
BT_SEQUENCE(spot, &found_dirt_task, &spiral_task);

/* normal cleaning */
BT_TASK(turn_left_task, turn_left);
BT_TASK(turn_right_task, turn_right);
BT_TASK(drive_on_task, drive_on);
BT_RANDOM(turn_away, &turn_left_task, &turn_right_task);
BT_SEQUENCE(bounce, &bumper_hit_task, &turn_away);
BT_PRIORITY(clean, &bounce, &drive_on_task);

BT_PRIORITY(behaviour, &housekeeping, &when_lifted, &at_cliff, &recovery,
            &battery, &bin, &spot, &clean);

/* ---- simulation -------------------------------------------------------- */

/* Scripted events stand in for the real sensors. */
static void read_sensors(vacuum_t *v)
{
    uint32_t t = v->tick;

    v->bumper = t == 5 || t == 52;
    v->cliff = t == 9 || t == 10;
    v->dirt = t == 13;
    v->lifted = t >= 16 && t <= 17;
    v->stuck = (t >= 21 && t <= 24)     /* frees itself */
               || (t >= 28 && t <= 41); /* needs a hand */
    v->bin_full = t >= 62 && t <= 70;
}

/* What the world does in response to the outputs. */
static void move_world(vacuum_t *v)
{
    int moving = v->out.left != 0 || v->out.right != 0;

    if (v->dock_distance == 0 && !moving) {
        v->battery += 10;
        if (v->battery > 100) {
            v->battery = 100;
        }
        return;
    }
    if (moving) {
        v->battery -= 1;
        if (v->going_home && v->out.left == 1 && v->out.right == 1) {
            v->dock_distance--;
        } else if (!v->going_home) {
            v->dock_distance = DOCK_DISTANCE;
        }
    }
}

int main(void)
{
    static vacuum_t v;
    bt_t brain, radio_tree;
    char last[64] = "";

    v.battery = 60;
    v.dock_distance = DOCK_DISTANCE;

    bt_init(&brain, &behaviour, &v);
    bt_seed(&brain, 7); /* use a hardware value on a real device */
    bt_init(&radio_tree, &radio, &v);

    for (v.tick = 2; v.tick <= 85; v.tick++) {
        read_sensors(&v);
        memset(&v.out, 0, sizeof(v.out));

        if (!v.stuck) {
            bt_reset(&wiggle); /* pick a new move next time */
        }
        (void)bt_tick(&brain);

        move_world(&v);

        /* print only when something changes */
        if (v.out.what != NULL && (strcmp(v.out.what, last) != 0 || v.out.beep)) {
            printf("t=%-3u battery %3d%%  wheels %2d %2d  fan %d  %s%s\n",
                   (unsigned)v.tick, v.battery, v.out.left, v.out.right,
                   v.out.fan, v.out.what, v.out.beep ? "  *beep*" : "");
            snprintf(last, sizeof(last), "%s", v.out.what);
        }
        (void)bt_tick(&radio_tree);
    }
    return 0;
}
