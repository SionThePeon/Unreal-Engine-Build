// Copyright Epic Games, Inc. All Rights Reserved.

using System;
using System.IO;
using UnrealBuildTool;

public class GopherGIS_Plugin : ModuleRules
{
	public GopherGIS_Plugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// The bridge lives in the UnrealIntegration (GopherGIS) repo, in external/unreal.
		// Its header is compiled in here, and the plugin loads the DLL from that repo's
		// build/unreal folder at runtime (see GopherGISLibrary.cpp).
		string GopherGISDir = FindGopherGISDir();
		PrivateIncludePaths.Add(Path.Combine(GopherGISDir, "external", "unreal"));
		PrivateDefinitions.Add("GOPHERGIS_SOURCE_DIR=\"" + GopherGISDir.Replace('\\', '/') + "\"");

		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Projects",
			"InputCore",
			"EditorFramework",
			"UnrealEd",
			"LevelEditor",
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
			"ProceduralMeshComponent"
		});
	}

	// Finds the UnrealIntegration checkout: the GOPHERGIS_DIR environment variable if set,
	// otherwise a folder named UnrealIntegration or UnrealIntegration-main next to this repo.
	private string FindGopherGISDir()
	{
		string FromEnvironment = Environment.GetEnvironmentVariable("GOPHERGIS_DIR");
		if (!string.IsNullOrEmpty(FromEnvironment))
		{
			if (!HasBridgeHeader(FromEnvironment))
			{
				throw new BuildException("GOPHERGIS_DIR is set to {0}, but {1} isn't there.",
					FromEnvironment, Path.Combine("external", "unreal", "gophergis_bridge.h"));
			}
			return Path.GetFullPath(FromEnvironment);
		}

		// Source/GopherGIS_Plugin -> Unreal-Engine-Build -> the folder that holds both repos
		string ReposDir = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", "..", "..", ".."));
		foreach (string Name in new string[] { "UnrealIntegration", "UnrealIntegration-main" })
		{
			string Candidate = Path.Combine(ReposDir, Name);
			if (HasBridgeHeader(Candidate))
			{
				return Candidate;
			}
		}

		throw new BuildException(
			"Couldn't find the UnrealIntegration repo. Clone it next to Unreal-Engine-Build " +
			"(as {0} or {1}), or set the GOPHERGIS_DIR environment variable to its folder.",
			Path.Combine(ReposDir, "UnrealIntegration"), Path.Combine(ReposDir, "UnrealIntegration-main"));
	}

	private static bool HasBridgeHeader(string Dir)
	{
		return File.Exists(Path.Combine(Dir, "external", "unreal", "gophergis_bridge.h"));
	}
}
