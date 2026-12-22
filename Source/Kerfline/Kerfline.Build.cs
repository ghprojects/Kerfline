using UnrealBuildTool;

public class Kerfline : ModuleRules
{
	public Kerfline(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ProceduralMeshComponent",
			"KerfSlicer",
			"KerfCombat",
			"KerfComic",
			"PhysicsCore",
			"AIModule", "NavigationSystem", "RenderCore", "RHI", "Niagara"
		});
	}
}
