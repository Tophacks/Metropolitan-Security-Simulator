# Single-district public alpha acceptance

## Scope

The alpha is the existing Harrowgate district, three agencies and 500
simulated residents. Play as security minister: set direction and resources,
appoint chiefs, inspect incidents and independent oversight, and observe
consequences over time. The authoritative simulation is the existing C++ core.
No new courts, elections, legislature, LLM dependency or hardware population
cap is required.

The release candidate is based on the last successful packaged
`desktop-preview` revision (`eb0f16fb6510e7690cd52284d3c037d5bd9f1a06`).
Experimental traffic and native Jolt branches are deliberately not merged;
their outstanding budget regression remains separate. Browser training-yard
physics is still available. Full physical-world collision response and
individual criminal organisations are not asserted to be implemented.

## How to play

1. Start the preview. The security minister's briefing shows real pending
   decisions, agency leadership, general balances and outcomes.
2. Select an agency. Inspect the chief, or open a search and interview
   candidates before appointing a replacement.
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
   week or use the 3D observer to inspect the living district.

This is a gameplay-interface change, not API-level authorization. The
existing developer command interface, chief concerns, agency requests and
independent oversight decisions are retained. Vice-minister delegation and
optional board participation require a separate governance design; they
are not claimed implemented.

## Previous candidate evidence

The first-week candidate passed GCC, Clang, MSVC, the real Chromium
playthrough, physical and asset checks. Its sanitizer job passed 45 of 46
test groups then reached the 60-minute workflow timeout during the last
group; the installer job was skipped. The new CI matrix splits all 46
groups into two disjoint sanitizer jobs (26 and 20), without dropping
assertions. The release gates below must pass on the updated candidate.

## Release gates

- [ ] All C++ groups, including the original leadership tests, pass in
  GCC, Clang, MSVC and sanitizers on this candidate.
- [ ] Command centre API tests and briefing unit tests pass.
- [ ] A real Chromium playthrough verifies minister control scope and completes appointment, policy, budget,
  oversight, seven days, save and exact reload; browser exceptions absent.
- [ ] Packaged Windows installer passes smoke test including that first
  week, simulated clock running and pausing on load, and every model
  served. The installer workflow must run on the candidate, not just a
  historical base.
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
```

The HTTP playthrough can also run without pytest:
`METROSIM=/absolute/path/to/metrosim python Tests/tools/test_alpha_playthrough.py`.
