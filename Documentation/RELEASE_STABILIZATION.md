# Desktop preview stabilization checkpoint

## Scope and integration decisions

This candidate is based on `desktop-preview` at `12b8c36c0dc0b029b86afb22ba5a9dff83facdfb`.
It preserves the simulation, assets, save schema and minister's authority.
No new gameplay features, installer release, license change or public release is included.

| Input | Decision |
|---|---|
| `feature/physical-emergency-operations` at `d544c9a06a73e6d8e7ec1f2f448ece72df90d6e5` | Reconciled in a merge; only a documentation revision differs from the preview after the merge. No source, asset or schema changes. |
| `feature/combat-movement-ai` at `e0e846378e88ceb1b09c8e18e91b7614a240b987` | Leave as an experimental branch. Its own `Documentation/ENGAGEMENTS.md` says the city's authoritative implementation is already `Simulation/Events`, and the alternative engine remains only for the old sandbox. Do not introduce a second engine or its separate developer fixtures into the release. |
| `assets/town12-source`, older disclaimer branch, `ip/mixed-licensing-review` | Preserve separately: archival data, duplicate documentation history, and separate licensing review. |

## Fixed and verified

Reproduced the existing save bug using a failed simulation response: the command centre returned success and replaced an existing save with zero bytes. The new save writer checks the complete JSON response before replacing a save, uses a unique partial file per request, and reports filesystem errors without replacing the previous file. Malformed HTTP request lengths now receive an explicit error rather than dropping a request in a handler exception. Unreadable saved files also receive an explicit error.

Fresh Linux checks against this candidate (portable GCC 14.2, C++20, `-O2`, `-DNDEBUG`, `-ffp-contract=off`):

| Check | Result |
|---|---|
| Core and CLI build | 65 translation units compiled and linked with the portable backend; CMake was not installed, so the same source set was built directly. |
| `python3 Tests/tools/test_save_safety.py -v` | Six passed: failed/truncated core replies, new-save rejection, exact valid writes, failed replacement, simultaneous writers, malformed HTTP lengths. |
| `METROSIM=.../build/metrosim python3 Tests/tools/test_alpha_playthrough.py -v` | Seven passed across the district, six-district region and Town12, including minister scope, appointments, budgets, oversight, simultaneous saves, exact restore and the natural week. |
| Node physical tests except the full Town12 asset-pack test, plus briefing tests | 66 passed. Asset registry supplied from the same pinned commit. |
| Eight named emergency demonstrations | All completed and continued identically after saving and loading partway through. |
| Chromium browser playthrough attempt | Blocked by the missing `/usr/lib/chromium/chromium` binary on this host; no graphical pass claimed. |

The regional natural week at seed 9 generated 222 incidents and 38 investigations; daily and seven-day advances yielded byte-identical saves. The Town12 acceptance week at seed 17 generated 143 incidents and seven assemblies. These are fictional simulation results, not real-world statistics.

The previous `desktop-preview` build at the pinned base had passing GCC, Clang and MSVC suites (94 groups each), 468 asset tests and 39 Python checks. Those CI results are inherited evidence for the unchanged native engine, **not** a successful installer or full regression result for this candidate.

## Release gates still to complete

- Run the complete candidate PR CI, including all sanitizers, browser regression, all assets, and Windows installation/upgrade/uninstall and installed observer smoke test.
- On a real Windows computer, install the candidate over the previous version after backing up saves. Open Town12 and the regional scenario, run and pause the clock, inspect scenes and the observer, save and reload, then verify the old saves still appear. Measure GPU frame intervals and inspect character, camera and vehicle glitches; record GPU, graphics setting, resolution and commit.
- Do not merge the candidate or publish a public alpha on the strength of local headless checks alone.
