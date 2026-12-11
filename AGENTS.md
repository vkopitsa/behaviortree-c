# Instructions for AI agents

behaviortree-c is a C99 behaviour tree library for microcontrollers.

To **use** the library in a project, read
[skills/behaviortree-c/SKILL.md](skills/behaviortree-c/SKILL.md).

To **change** the library:

- Layout: `include/bt.h`, `src/bt.c`, `tests/`, `examples/`, `bench/`, `docs/`.
- Run `make test examples cxx` after every change.
- If the machine has `arm-none-eabi-gcc`, also run `make size`.
- Do not use the heap, libc calls or writable static data in `src/bt.c`.
- Keep nodes `const`.
- Make sure that the macros compile as C99 and as C++11.
- Add a test to `tests/test_bt.c` for every change in behaviour.
- If behaviour or size changes, update `README.md`, `docs/` and the skill.
