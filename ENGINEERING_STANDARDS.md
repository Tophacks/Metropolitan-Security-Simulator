# Engineering standards

## C++ in the core
- C++20, standard library only. No exceptions, RTTI, threads, globals or wall-clock time.
- Never iterate an unordered container or compare pointers where the order can reach the state.
- Use the subsystem's own random stream. Never use `rand` or `<random>` distributions; their results differ between libraries.
- Names say what a thing is. Comments say why, not what. `.clang-format` settles layout.
- No warnings with GCC, Clang and Visual Studio.

## C++ in Unreal
- Follow Epic's coding standard. Keep logic in the core and presentation in the plugin.
- Unreal code reaches the core only through `MetroCity.h`.

## Python
- Python 3.11 or later, standard library where practical. Generators are pure functions of their specification.

## Tests
- New behaviour comes with a test that fails without it. Fix a failing test's cause; do not weaken or skip it.
- Tests about chance run enough cases to be stable, with fixed seeds.
- A change that alters outcomes on purpose says so in the pull request.

## Performance
- Quote only numbers you measured, with the machine and the command. Put them in `Benchmarks/results`.
- Work per simulated hour should grow no faster than the number of agents.

## Assets
- Every asset has a specification, passes validation at three levels of detail and has been looked at in a render.
- Insignia, uniforms and liveries are original and fictional.

## Content
- Lawful assembly is never modelled as violence.
- Sensitive scenarios stay abstract. No real operational procedures, weapon performance figures or methods of causing harm.
- No real people, agencies or current events.
