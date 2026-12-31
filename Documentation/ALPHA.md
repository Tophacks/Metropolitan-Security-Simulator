# Playable alpha

## Town12

The alpha is played in Harrowgate on the streets of Town12.

**Windows.** Run `MetropolitanSecurityPreview-Setup.exe` and open the game from its desktop icon, or
**Command centre** in the Start menu. Nothing else is needed: neither
CARLA, Docker nor Python. The game opens in your browser and needs no internet connection. Saves are kept in
`%LOCALAPPDATA%\MetropolitanSecurity\town12-saves` and stay when you uninstall. The installer is not signed, so Windows may show a warning. Close the simulator before running a newer setup; it stages the replacement beside the old version, replaces program files in place, and retains saved cities. If the files are locked or activation fails, setup stops without deleting the previous version.

**From source.**

```bash
python Tools/command_centre/server.py --town12
```

The default seed is 7. If you give no order at all, the city still has working days and quiet nights, crime, emergencies,
assemblies, investigations, recovery and the vice-minister's reports. The exact events depend on the seed and the version.
`Tests/tools/test_alpha_playthrough.py` uses Town12 seed 17 for its tested week, including both peaceful and disorderly assemblies.

The patrol cars are CARLA's police car. Pause, choose a speed or skip a day at the top. Open **3D observer** and choose *Incident* to watch officers and medics at work.

# Metropolitan regional alpha candidate

## Launch

Build the existing dependency-free C++20 core and launch the six-district city:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
python Tools/command_centre/server.py --region --seed 9
```

Open http://127.0.0.1:8710. The original one-district prototype remains
available without `--region`. The installed Windows preview opens Town12 by
default; choose **Greater Harrowgate (generated city)** in the Start menu for
the regional scenario. Use the pinned Jolt workflow documented in
[NATIVE_PHYSICS.md](NATIVE_PHYSICS.md) for the optional native backend.

## A first week in office

Greater Harrowgate has six districts, fourteen agencies, 420,000 represented
residents and 3,000 individually simulated residents. Seed 9 is a reproducible
natural week; no test commands manufacture incidents. Leave it running or
advance a day at a time. In the tested unattended run there were peaceful
demonstrations, separate public disorder, property and violent crime, fires,
medical events, collisions, investigations and repair records. Your decisions
may change the sequence, as may a future simulation version.

1. Begin with the minister's briefing. Review reported rather than hypothetical
   incidents, regional risk, confidence and the vice-minister's daily review.
2. Review regional police leadership. Municipal, provincial, regional marine
   police and transit police are eligible for ministerial appointments. Federal,
   emergency and other independent leadership is informational only. They retain
   autonomous mandates, deployments and staffing.
3. Review an appointment search without committing time. Choose **Attend
   personally (2 hours)** to occupy the minister; the city keeps running,
   candidate evidence and appointments for that board remain available, and
   unrelated executive decisions wait. A vacancy is normally filled by the
   delegated office if the minister makes no appointment within 60 days.
4. Allocate the security envelope, review oversight, and observe how chiefs
   translate broad police policy into practice. There are no per-unit dispatch
   or firefighting controls in the minister interface. The playable HTTP
   commands enforce this authority; the separate headless developer protocol
   retains unrestricted fixtures and experiments.
5. Advance through seven days and inspect the daily review. Save and restore.
   The natural-week test compares the entire persisted world byte for byte
   between seven daily skips and one 168-hour skip.

## Accounting correction

An open or delayed order reserves its unpaid invoice before new buying or
cost reduction. Excess uncommitted funds are returned to the general account,
retaining one month's planned discretionary allocation and signed commitments.
Overtime payments now appear in payroll. No leadership bonuses, seeds, or
acceptance thresholds were changed. The original four-seed 365-day test passed
69 checks (zero failures), with total-cash advantages of 230,466; 303,460;
146,618; and 528,705 (mean 302,312).

## Regional life (save version 10)

Actual results and limitations are recorded in [REGIONAL_VALIDATION.md](REGIONAL_VALIDATION.md).

- Persistent networks use stable civilian membership, influence and linked
  property/financial-crime cases. Only supported completed investigations affect
  network influence and appear in the ministry aggregate. This is a strategic
  crime model; it has no detailed criminal tactics or court procedure.
- A lawful gathering has actual residents with distinct intentions, agitation
  and journeys to and from the scene. Dialogue and perceived conditions influence
  individual behaviour; a separate disorder event requires observed disorder.
  Independent public disorder remains possible. The assembly is never relabelled.
- Statistically generated road collisions can damage persistent cars actually
  travelling on the affected road. An injured driver waits for medical responders;
  treatment and recovery depend on the response time. The existing tow,
  obstruction, component damage and repair systems handle the car. If no
  individually simulated driver is there, the incident represents the background
  population, without attaching arbitrary injuries to other people.
- Agency assessments record first receipt, initial classification, corrections,
  confidence and on-scene verification. Sharing is delayed and cooperation
  matters. The vice-minister report is an hourly summary of received assessments
  and outstanding investigations, not a dump of hidden network membership.
- Save version 10 persists these records and their independent RNG. Older
  regional saves continue with legacy rules; start a new regional city to
  enable the new systems. The district prototype keeps its legacy event rules.

## What is still not the complete game

- Jolt supplies a real native static-contact/clearance query and portable
  equivalent. Full authoritative continuous moving-body contact and collision
  avoidance are not implemented; road collisions are statistical events tied to
  real moving vehicles, not engine-detected rigid-body impacts. Hospital
  transfer is event-based, not an ambulance passenger journey. Full crowd
  dynamics, building interiors and firefighting/smoke remain incomplete.
- The crime model is strategic and does not reproduce a detailed criminal
  economy or individual investigative evidence graph.
- Agency reports are scoped incident assessments rather than a complete
  per-institution knowledge graph. The vice-minister is represented by
  reporting and board delegation, not an independently animated character with
  a daily schedule. Board attendance is a calendar commitment on an existing
  appointment search, not a full regional council.
- A reproducible headless alpha week does not prove Windows installation,
  interactive graphics performance, or production readiness. Courts are
  intentionally deferred. No Kinora dependency or artificial hardware ceiling
  has been added.

## Release gates

- [ ] All C++ groups, including the original leadership tests, pass in
  GCC, Clang, MSVC and sanitizers on this candidate.
- [ ] Command centre API tests and briefing unit tests pass.
- [ ] A real Chromium playthrough completes appointment, policy, budget,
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

## Installed observer performance

The Windows installer job records 30 measured animation-frame intervals each
in aerial and on-foot mode, draw calls, triangles and the WebGL renderer
at 640 × 360 using software rendering. The output is compatibility evidence,
not RTX performance. For an actual GPU test on your Windows computer, install
the candidate, install Node and Playwright in a source checkout, then run:

```powershell
$env:METRO_INSTALLED_HOME = "$env:LOCALAPPDATA\Programs\MetropolitanSecurityPreview"
$env:METRO_GPU = "1"
node Tests/command_centre/observer.mjs
```

This requests the default browser GPU path, at 1440 × 900 with the default
observer detail. Confirm the reported WebGL renderer actually names the GPU
before interpreting the results. No artificial hardware limit is imposed.
