using UnrealBuildTool;

public class KerfSlicer : ModuleRules
{
	public KerfSlicer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ProceduralMeshComponent",
			"PhysicsCore",
			"DeveloperSettings",
			"EnhancedInput",
			"KerfCombat",
			"Niagara",
			"RenderCore",
			"RHI"
		});
	}
}
