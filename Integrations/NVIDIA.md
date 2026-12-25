# NVIDIA technology

Nothing here is integrated yet. The project does not need an NVIDIA card, and it has no partnership with NVIDIA.

Findings from NVIDIA's public pages, December 2026. Check them again before starting; the plugins follow Unreal releases by some months.

| Technology | What we found | Decision |
|---|---|---|
| DLSS | [Plugin archive](https://forums.developer.nvidia.com/t/nvidia-dlss-unreal-engine-plugin-archive/377564) lists builds up to Unreal 5.7. No 5.8 build found | Wait for a 5.8 build. Unreal's own TSR is the default for everyone |
| RTX features | Unreal's Lumen hardware ray tracing works across vendors | Use the engine's feature, not a separate branch |
| ACE and Audio2Face-3D | [Unreal plugin 2.5](https://docs.nvidia.com/ace/ace-unreal-plugin/2.5/ace-unreal-plugin-support-matrix.html) supports 5.5 and 5.6. Plugin source is MIT; [model weights](https://raw.githubusercontent.com/NVIDIA/Audio2Face-3D/release/README.md) have their own NVIDIA licence | Not possible on 5.8 yet. Speech and facial animation would be an optional plugin |
| TensorRT and GPU inference | No model of ours needs it | Reconsider when an adviser model is slow |
| Nsight Graphics | Free external profiler | Any contributor with an NVIDIA card may use it |
| GPU asset rendering | Blender's Cycles can use OptiX | Review renders work on the CPU; add a device option when someone can test it |

## Rules
1. Each feature lives in its own plugin that is off by default. The project must build with the plugin folder missing.
2. Read and record the licence before the first line of code. SDKs, plugins and weights are never committed.
3. AI output enters the simulation only as an `advise_official` command.
4. Report measured results with the card and driver version, or none.
