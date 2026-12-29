# Character playtest: original city and native Town12

Two separate modes are available. Neither is proof of the final integrated
Town12 alpha. Our original city still uses the C++ world and existing Jolt
physical layer; the native preview uses the official CARLA runtime as-is.

## Original game: choose a character

With the complete original model pack installed in `CityAssets/Exports`,
start `python Tools/command_centre/server.py --region --seed 9`.

Open `http://127.0.0.1:8710/observer.html?character=response_officer&play=1`.
Choose among the 50 character appearances using **On-foot character**. You
can also select before entering **On foot** or in the training yard.
Character switching starts a new local physical avatar; it is not a change
to an agency's staffing, authority or personnel, and the ministry remains
unable to issue officer-level orders. The on-foot city requires the selected
GLB at the chosen LOD; the training yard retains its existing explicitly
labeled stand-in fallback when no models were built.

## Native Town12: real CARLA police character preview

Download the **official CARLA 1.0 Windows binary release** from
https://carla-ue5.readthedocs.io/en/latest/start_quickstart/ . This is a
separate runtime, not the 225 GB source/engine checkout, and must be
obtained directly from upstream under its own terms. We do not include
CARLA or Unreal binaries/assets in our game's public repository.

1. Extract the release. In PowerShell in its extracted directory:
   ```powershell
   .\CarlaUnreal.exe -quality-level=Low
   ```
   Use a fresh, dedicated server on localhost, not a shared running simulation.
2. In a second PowerShell terminal, install the matching Python wheel
   (use a Python version supported by its filename) and pygame:
   ```powershell
   python -m venv .venv
   .\.venv\Scripts\python.exe -m pip install (Get-ChildItem PythonAPI\carla\dist\carla-*.whl | Select-Object -First 1 -ExpandProperty FullName)
   .\.venv\Scripts\python.exe -m pip install pygame
   ```
3. Run the headless **actual-runtime** verification first:
   ```powershell
   .\.venv\Scripts\python.exe C:\Projects\Metropolitan-Security-Simulator\Tools\town12\play.py --load-town12 --smoke --report town12-preview.json
   ```
   It requires the real map, matching server/client versions, both exact
   officer blueprints, successful actual actor spawning and observed walking
   displacement. It restores server settings and destroys only the actors it
   created. It reports failure rather than substituting a different map/model.
4. Launch the actual RGB camera client:
   ```powershell
   .\.venv\Scripts\python.exe C:\Projects\Metropolitan-Security-Simulator\Tools\town12\play.py --officer female
   ```
   WASD and mouse move/look, Shift runs, Space jumps, 1/2 switches between
   the female and male police models (a new navigation spawn), Esc closes the
   preview. Lower the window size with `--width 800 --height 450` if needed.
   Use the normal graphical runtime; a null renderer does not produce images.

CARLA UE5's official pedestrian catalogue identifies the female
`walker.pedestrian.0020` and male `walker.pedestrian.0031` as the two police
characters. No native SWAT actor is documented. Our original
`response_officer` and agency response uniforms are separate generated
assets, not CARLA models. They cannot be loaded as new CARLA actors by
this Python client.

## Evidence and limits

Local tests exercise registry selection, all 50 original avatars moving under
the existing Jolt character controller, and the preview's map, blueprint,
direction and cleanup guards. Unit mocks are not evidence of real CARLA.
The dedicated CI workflow separately checks actual original GLB rendering
in the observer and tries a headless native Town12 runtime smoke test.
Do not count a catalogue match, CI submission, or mocked test as successful
native gameplay. The native graphical client and performance on Windows/RTX
require an actual local graphical run. Town12 geometry, materials, navigation
and original character meshes have not yet been integrated into a single
runtime with the C++ simulation; that remains the full alpha gate.
