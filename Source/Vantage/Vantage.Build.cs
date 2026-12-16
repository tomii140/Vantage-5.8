
using UnrealBuildTool;

public class Vantage : ModuleRules
{
	public Vantage(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"WebSockets",
			"Json",
			"JsonUtilities",
			"UMG",
			"Slate",
			"SlateCore",
			"HTTP",
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });
	}
}
