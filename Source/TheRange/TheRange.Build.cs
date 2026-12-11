using UnrealBuildTool;

public class TheRange : ModuleRules
{
	public TheRange(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// No unity builds: four toys share one module and every file carries its own anonymous-namespace cvars/Colors.
		// Adaptive unity re-bundled them after any edit and the blobs collided (CvVolume, CvDebugHud, Colors, Mph). 24 files, fine unbundled.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });


		// Runtime-built meshes and their convex collision (ShapeKit).
		PrivateDependencyModuleNames.AddRange(new string[] { "AudioMixer" }); // [audio-hook] procedural machine audio
		PrivateDependencyModuleNames.AddRange(new string[] { "NetCore" }); // [crew-hook] replication

		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription", "PhysicsCore" });
		// The range dummy (OverwatchDummy): a skinned body built from a mesh description when the mannequin is missing.
		PrivateDependencyModuleNames.AddRange(new string[] { "SkeletalMeshDescription", "AnimationCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Range targets: MetaHuman groom components (HairStrands arrives as a dependency of the MetaHumanCharacter plugin).
		PrivateDependencyModuleNames.AddRange(new string[] { "HairStrandsCore", "AssetRegistry", "ChaosClothAssetEngine" });
	}
}
