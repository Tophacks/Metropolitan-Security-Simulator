# License compliance

## Distribution review

- Include the Apache 2.0 license and retain applicable notices for source and binary distributions. Mark modified Apache files as required by section 4.
- For CC BY 4.0 assets, retain supplied attribution, link the license and identify modifications. Keep imported CARLA attribution separate from generated project assets.
- Include the bundled MIT license texts for three.js and Jolt. Check optional native and benchmark dependencies against the actual release contents.
- Unreal Engine, Marketplace and NVIDIA materials can have separate terms. Review each dependency and do not assume the project license covers it.
- Preserve relevant notices in release packages and asset sidecars. Audit the final archive, including generated files.

## Open issues

Confirm contributor authority, upstream CARLA content dependencies and any third-party trademarks before distribution. Review the current asset manifests against the exact upstream revision. Assess dependencies of raw source snapshots separately from converted outputs.

Apache 2.0 and CC BY 4.0 apply to different material. Neither license establishes ownership of third-party inputs. CC BY 4.0 grants no patent or trademark rights. A project NOTICE file can collect required attributions, but must not add restrictions. Use SPDX identifiers on project-owned source files where scope is verified. Generate a release software bill of materials covering bundled components and versions when packaging releases.
