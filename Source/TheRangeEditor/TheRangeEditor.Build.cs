using UnrealBuildTool;

public class TheRangeEditor : ModuleRules
{
	public TheRangeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"MaterialEditor",
			"AssetRegistry",
			"MeshDescription",          // OverwatchAnatomyCommandlet builds static meshes from the anatomy parts
			"StaticMeshDescription",
			"PhysicsCore",
			"TheRange",                 // OverwatchBakeMaterialsCommandlet saves the runtime module's code-built materials
		});
	}
}
