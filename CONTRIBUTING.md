# Contributing

New here? Read [Documentation/ONBOARDING.md](Documentation/ONBOARDING.md) first, then pick a task from [Documentation/TASKS.md](Documentation/TASKS.md).

## Make a change
1. Open or claim an issue, so that two people do not do the same work.
2. Create a branch such as `transport/tram-lines`.
3. Keep the change to one subject. Aim for under 400 changed lines, not counting generated files.
4. Run the checks for what you touched.
5. Open a pull request and fill in the template. One owner of the subsystem reviews it.

## Checks

| You changed | Run |
|---|---|
| The core | `clang-format -i` (version 18) on the files, then `cmake --build build && ctest --test-dir build -j4` |
| Memory or container code | the same with `-DMETRO_SANITIZE=ON` |
| Assets | `python -m CityAssets registry && python -m pytest Tests/assets` |
| The command centre | `python -m pytest Tests/tools`, and try it in a browser |
| The physical layer | `node --test "Tests/physical/*.test.mjs"` and `node Tests/physical/browser.mjs` |
| The Unreal plugin | `python -m pytest Tests/simulation`, and compile it in the editor |

## Credit
Add yourself to [CONTRIBUTORS.md](CONTRIBUTORS.md) in your first pull request, with the name you want shown. Design, writing, testing and review count as much as code.

## Licensing
By contributing you agree that your code is licensed under Apache-2.0 and your assets under CC BY 4.0, and you confirm that you have the right to give them. Do not paste code or models from elsewhere without naming the source and licence in the pull request. Never commit Unreal Engine, City Sample or NVIDIA files.

Say so in the pull request if a tool generated a substantial part of the work. You remain responsible for it.

## Provenance and sign-off

Submit only work you created or are authorized to contribute. Identify upstream sources, exact revisions, licenses and modifications in the pull request. Identify substantial AI assistance and verify the output and its inputs. Do not include confidential material.

A Signed-off-by line may be used to certify the Developer Certificate of Origin 1.1 at https://developercertificate.org/. A sign-off does not transfer copyright. Do not sign for another person. Existing contributions retain their existing rights. Contact maintainers privately if ownership or an employer agreement is unclear.

See IP_POLICY.md and Documentation/IP/LICENSE_COMPLIANCE.md for distribution guidance.
