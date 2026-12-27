# Work you can pick up

These tasks are independent unless "needs" says otherwise. Open an issue to claim one. S is up to a day, M a few days, L a week or more.

## First tasks
| # | Task | Size | Done when |
|---|---|---|---|
| 1 | Build and test on Windows with Visual Studio | S | tests pass, or an issue records each failure |
| 2 | Build and test on macOS | S | as above |
| 3 | Measure your computer with `Benchmarks/run.py` | S | results file merged |
| 4 | Measure the browser observer on a real graphics card at each detail level | S | table in `Benchmarks/README.md` |
| 5 | Add three incident types to the catalogue | S | a test shows each one starts and ends |
| 6 | Design another district scenario | M | passes the scenario tests |

## Core and institutions
| # | Task | Size | Done when |
|---|---|---|---|
| 7 | Done: version 1 saves load, are converted and continue | | `test_a_stored_version_1_save_is_converted_and_continues` |
| 8 | Profile the 12,000-resident region and remove the largest cost | M | before and after benchmark |
| 9 | Courts: cases follow investigations | L | verdicts reach confidence and careers |
| 10 | Legislature that votes on budgets and powers | L | the Director can lose a vote |
| 11 | Union and staff morale negotiations | M | a contract changes retention |
| 12 | Mutual-aid agreements between agencies | M | the cost of borrowed units is shared |
| 37 | Protocols by district, so that a contested kind of work is divided | M | both marine agencies keep a fair share |

## People and AI
| # | Task | Size | Done when |
|---|---|---|---|
| 13 | Family and friendship ties between residents | M | opinions spread along ties |
| 14 | Officials form factions | L | visible in appointments and leaks |
| 15 | Extend `Tools/officer_adviser` to officials, with `advise_official` | S | replay works with the adviser off |
| 16 | Tool that compares policies over many seeds | M | table with spread, not a single run |

## Traffic and recovery
| # | Task | Size | Done when |
|---|---|---|---|
| 17 | Traffic signals and turn delays | M | benchmark within 20% |
| 18 | Rail line with stations | L | residents use it |
| 19 | Utilities: power and water outages | L | an outage affects other systems |
| 20 | Weather damage to roads over years | S | long-run test stays stable |

## Unreal
| # | Task | Size | Done when |
|---|---|---|---|
| 21 | **Compile the plugin in Unreal 5.8 and fix what breaks** | M | the editor opens the project. Everything else here needs this |
| 22 | Run the asset import and correct scale and orientation | M | needs 21 |
| 23 | Test map, light and sky at the low and high profiles | M | needs 22 |
| 24 | Command centre in UMG, using `GetStateJson` | L | needs 21 |
| 25 | Draw wall holes, dents, fire and smoke in Unreal from `City::sites`, using the `fracture_*` panels | L | looks like the browser observer for the same save. Needs 22 |
| 26 | Install City Sample, study it and write up traffic and crowds | M | document only, no Epic files |
| 27 | Mass crowds driven by `visibleAgents` | L | needs 21 and 26 |

## Assets
| # | Task | Size | Done when |
|---|---|---|---|
| 28 | Textures and dirt for vehicle materials | M | renders reviewed |
| 29 | More residents: ages, clothing, mobility aids | M | eight new characters |
| 30 | Damaged roofs and visible floors behind broken walls | L | used at repair stages |
| 31 | Trees, shop signs and breakable traffic signals | M | placed in the observer, with a broken state |
| 32 | Interiors for police headquarters | L | passes budget checks |
| 41 | Tools and radios held in the closed hand | M | the work and radio clips no longer grip empty air |
| 38 | More base heads, so that faces are less alike | L | a reviewer cannot group portraits by generator |
| 39 | Softer hairlines and partings, and hair that swings | M | renders reviewed; hair clears the shoulders in every clip |
| 40 | Check that clothing layers do not pass through each other in motion | M | part of `python -m CityAssets people` |

## Command centre
| # | Task | Size | Done when |
|---|---|---|---|
| 33 | Keyboard and screen-reader review | M | issues filed and top five fixed |
| 34 | Tutorial for a new Director's first week | M | tested with three new players |
| 35 | Compare two saves side by side | M | history charts share one scale |
| 36 | Frame-rate work in the observer: merge draws, load by distance | M | before and after measurements |
