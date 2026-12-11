# behaviortree-c documentation

behaviortree-c is a behaviour tree library for microcontrollers and small
devices, written in C99. It is a port of
[behaviortree-go](https://github.com/vkopitsa/behaviortree-go).

A behaviour tree decides what a device should do next. You write small
functions that check or do one thing, arrange them in a tree, and call
`bt_tick()` from your main loop. The tree picks which functions run, based on
what the others report.

It suits devices with several behaviours that compete for the same hardware: a
robot that patrols but stops to recharge, a pump controller with fault
handling, a toy that reacts to buttons and sensors.

| Document | Content |
|---|---|
| [guide.md](guide.md) | how a tick works, writing tasks, patterns, common mistakes |
| [api.md](api.md) | every type, function and macro |
| [running.c](../examples/running.c) | smallest example: a task that takes several ticks |
| [guard_dog.c](../examples/guard_dog.c) | priorities and random choice |
| [vacuum.c](../examples/vacuum.c) | robot vacuum: every node type, timeouts, radio queue |
| [Skill for AI agents](../skills/behaviortree-c/SKILL.md) | rules that let a coding agent use the library correctly |
| [Main README](../README.md) | quick start, memory and speed |
