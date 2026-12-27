# Regional alpha acceptance

## Scope

The primary alpha scenario is Greater Harrowgate: six districts, fourteen
agencies, 3,000 simulated residents, and 810 initial personnel. The original
one-district Harrowgate (three agencies and 500 residents) remains available
for onboarding. The security minister sets leadership, strategic policing
direction and resources, reviews agency performance and independent
oversight, and observes consequences over time. The existing C++ simulation
remains authoritative. No new courts, elections, legislature, LLM dependency
or customer hardware population cap is required.

The Windows application's default Command centre shortcut starts the region.
First district starts the smaller scenario; Training yard starts the standalone
physical demonstration. Existing district saves remain in
`%LOCALAPPDATA%\MetropolitanSecurity\saves`; regional saves are stored
separately in `region-saves` under the same parent. Installed shortcuts do
not delete previous saves. For development:

```sh
python Tools/command_centre/server.py --region
# The original district remains the default for existing CLI workflows.
python Tools/command_centre/server.py
# The engine's existing --civilians option still allows custom populations.
```

The release candidate is based on the last successful packaged
`desktop-preview` revision (`eb0f16fb6510e7690cd52284d3c037d5bd9f1a06`).
Experimental traffic and native Jolt branches are deliberately not merged;
their outstanding budget regression remains separate. Browser training-yard
physics is still available. Full authoritative physical-world collision
response and individual criminal organisations are not asserted to be implemented. The observer’s local
physical layer still reports building damage to the core; local injuries
are not yet persistent simulation injuries.

## How to play

1. Start the preview. The security minister's briefing shows real pending
   decisions, agency leadership, general balances and outcomes.
2. Inspect district confidence and current incidents. Select an agency and
   inspect its chief. Routine vacant posts are handled by the existing
   delegated deputy office (presented as the vice-minister's office).
   Join an active appointment board only if you choose: inspect candidates,
   interview, or appoint. Simply opening or leaving the board makes no
   simulation changes. With no minister decision, the underlying office
   settles vacant posts after its existing 60-day search period.
3. Allocate agency budget shares. For municipal and provincial policing,
   set broad strategic directives. Review independent oversight funding
   and findings in Decisions. Agencies choose their own purchases, staffing,
   deployment and operational actions. Fire/EMS and other agencies expose
   leadership and budget controls on the agency screen, not policy or staffing
   sliders. Recovery and inter-agency agreements are reports, not direct orders.
   Detailed records remain available in agency files.
4. Advance a day at a time. Briefing displays the latest available daily
   public confidence, morale, incident totals and response times. Historical
   totals are withheld if daily records have been sampled. Changes are
   observations, not guarantees that a policy caused the change.
5. Review the first week, then save and load the city. Continue for another
   week or use the 3D observer to inspect the living region. In Aerial
   mode, Next cycles through every district. Headquarters cycles through
   the agencies.

This is a gameplay-interface change, not API-level authorization. The
existing developer command interface, chief concerns, agency requests and
independent oversight decisions are retained. Appointment boards expose
the existing autonomous recruitment process, not a new general government
or security council model. The minister's optional participation is an
interface for the existing search, interview and appointment commands.

## Previous candidate evidence

The single-district candidate at `cadaa2f12a46d1f8d68ba28f7e44312e9b3fe1b7`
passed [all ten CI jobs](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/52046394815):
GCC, Clang, MSVC, both sanitizer shards (all 46 C++ groups), real Chromium
playthrough, physics, assets, model build, format and installed Windows
smoke test. This confirms the prior installer artifact, not the updated
regional installer.

Local regional evidence on the unchanged core (seed 7):

- First week: 177 incidents, 175 resolved; exact save and map restoration.
- Day 76: a vacant chief post filled by the delegated office without
  a player appointment. The persisted candidate search closed.
- Headless `metrosim bench --scenario Simulation/Data/metropolitan_region.json
  --days 7 --seed 7`: 1.628 seconds simulation time on the development
  host, 1,750,997 events, 5.15 MiB save and 108.6 MiB peak process memory.
  One run is not a hardware recommendation or a graphics/FPS benchmark.
- Separate one-day headless region run with `--civilians 50000`: 3.719
  seconds, 1,726,628 events, 25.97 MiB save, 1.477-second load, 617.6 MiB
  peak process memory. No GPU or continuous visual performance was measured.
- Map registry check: 932 buildings, 587 road/water edges, 2,300 props
  and 20,186 parking spaces; every building and prop model ID was present
  in the asset registry. This is not evidence of successful rendering.

The updated candidate must pass its own CI, including real regional UI and
installed observer checks, before being considered release-ready.

## Release gates

- [ ] All C++ groups, including the original leadership tests, pass in
  GCC, Clang, MSVC and sanitizers on this candidate.
- [ ] Command centre API tests and briefing unit tests pass.
- [ ] Real Chromium playthroughs of both scenarios verify minister control scope,
  optional appointment boards, appointment, policy, budget, oversight, seven
  days, save and exact reload; browser exceptions absent.
- [ ] Packaged Windows installer passes smoke test including that first
  week, simulated clock running and pausing on load, scenario shortcuts,
  and every model served. A real software-WebGL smoke test must render the
  installed region, visit six districts and fourteen agency headquarters,
  follow a clock advance and enter/leave the on-foot view. The installer
  workflow must run on the candidate, not just a historical base.
- [ ] A contributor runs the installed application interactively on actual
  Windows hardware, including the observer and training yard and records
  performance and any visual or input problems.

The first four software gates are CI-verifiable; the final gate requires real
Windows testing. A working simulator or a successful headless installer
test alone is not evidence of graphics performance.

## Local checks

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
python -m pytest -q Tests/tools Tests/simulation
node --test Tests/command_centre/briefing.test.mjs
npm install --no-save playwright@1.63.0
npx playwright install chromium
node Tests/command_centre/browser.mjs
METRO_REGION=1 node Tests/command_centre/browser.mjs
# After generating the models:
node Tests/command_centre/observer.mjs
```

The HTTP playthrough can also run without pytest:
`METROSIM=/absolute/path/to/metrosim python Tests/tools/test_alpha_playthrough.py`.
