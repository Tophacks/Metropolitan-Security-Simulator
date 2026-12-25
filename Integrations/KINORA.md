# Kinora and other character AI

No Kinora code is included. This page describes the interface that an outside cognition or story system would use.

| Need | Use |
|---|---|
| Know what an official is facing | `detail` with kind `official`, over `metrosim serve` |
| Suggest an action | the `advise_official` command: agency, option and a strength from 0 to 1. The official may ignore it |
| Know and advise an officer | `detail` with kind `officer`, and the `focus_officer` and `advise_officer` commands. `Tools/officer_adviser` is a working example that runs any program you give it |
| Shape decisions inside the process | implement `CognitionProvider` in `Intelligence/Cognition.h`. It must be a pure function, and its effect is capped at ±0.15 |
| React to events | read the log in `state` |

An adapter that uses code from another project needs that project's licence, or written permission from its owner, first.
