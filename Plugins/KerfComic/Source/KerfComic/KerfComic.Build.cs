// Kerf Comic - MIT licensed, see LICENSE.
using UnrealBuildTool;

public class KerfComic : ModuleRules
{
	public KerfComic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "Renderer", "RHI", "Projects" });
	}
}
