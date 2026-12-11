# behaviortree-c documentation

behaviortree-c is a behaviour tree library for microcontrollers and small
devices, written in C99. It is a port of
[behaviortree-go](https://github.com/vkopitsa/behaviortree-go).

A behaviour tree decides what a device does next. You write small functions.
Each function checks one thing or does one thing. You put the functions in a
tree and call `bt_tick()` from your main loop. The results of the functions tell
the tree which function to run next.

Use it when several behaviours use the same hardware. Examples:

- a robot that patrols and stops to charge
- a pump controller that handles faults
- a toy that reacts to buttons and sensors

| Document | Content |
|---|---|
| [guide.md](guide.md) | how a tick works, writing tasks, patterns, common mistakes |
| [api.md](api.md) | every type, function and macro |
| [running.c](../examples/running.c) | smallest example: a task that takes several ticks |
| [guard_dog.c](../examples/guard_dog.c) | priorities and random choice |
| [vacuum.c](../examples/vacuum.c) | robot vacuum: every node type, timeouts, radio queue |
| [Skill for AI agents](../skills/behaviortree-c/SKILL.md) | rules that let a coding agent use the library correctly |
| [Main README](../README.md) | quick start, memory and speed |
