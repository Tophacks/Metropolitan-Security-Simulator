// SPDX-License-Identifier: Apache-2.0
using UnrealBuildTool;

public class MetropolitanSecurityTarget : TargetRules
{
	public MetropolitanSecurityTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("MetropolitanSecurity");
	}
}
