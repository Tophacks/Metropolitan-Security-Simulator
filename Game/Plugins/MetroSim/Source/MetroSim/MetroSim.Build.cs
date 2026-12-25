// SPDX-License-Identifier: Apache-2.0
using System.IO;
using UnrealBuildTool;

public class MetroSim : ModuleRules
{
	public MetroSim(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs; // a precompiled header would put Unreal macros in front of the core
		CppStandard = CppStandardVersion.Cpp20;
		// Floating-point contraction would let the same seed diverge between machines.
		FPSemantics = FPSemanticsMode.Precise;
		// The core defines file-local helpers, so its translation unit must not be merged with others.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "DeveloperSettings", "GeometryCollectionEngine" });

		string Repository = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../../../.."));
		PrivateIncludePaths.Add(Repository);
		PrivateIncludePaths.Add(Path.Combine(Repository, "Simulation"));
	}
}
