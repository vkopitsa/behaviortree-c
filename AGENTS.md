# Instructions for AI agents

behaviortree-c is a C99 behaviour tree for microcontrollers.

To **use** the library in a project, read
[skills/behaviortree-c/SKILL.md](skills/behaviortree-c/SKILL.md).

To **change** the library:

- Layout: `include/bt.h`, `src/bt.c`, `tests/`, `examples/`, `bench/`, `docs/`.
- Run `make test examples cxx` after every change, and `make size` if
  `arm-none-eabi-gcc` is installed.
- No heap, no libc calls and no writable static data in `src/bt.c`.
- Keep nodes `const`.
- The macros must compile as C99 and as C++11.
- Add a test to `tests/test_bt.c` for every change in behaviour.
- When behaviour or size changes, update `README.md`, `docs/` and the skill.
