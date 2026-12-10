// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class GopherGIS_Plugin : ModuleRules
{
	public GopherGIS_Plugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// The bridge header lives in the repository's Shared-Plugins submodule.
		string BridgePath = Path.Combine(ModuleDirectory, "../../../../../Plugins/gophergis_bridge");
		PrivateIncludePaths.Add(Path.GetFullPath(BridgePath));

		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Projects",
			"InputCore",
			"EditorFramework",
			"UnrealEd",
			"ToolMenus",
			"CoreUObject",
			"Engine",
			"Slate",
			"SlateCore",
			"AssetRegistry",
			"ImageCore",
			"ImageWrapper",
			"Json",
			"Landscape",
			"Foliage",
		});
	}
}
