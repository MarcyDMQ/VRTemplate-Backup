using UnrealBuildTool;

public class SERIALCOM : ModuleRules
{
    public SERIALCOM(ReadOnlyTargetRules Target) : base(Target)
    {
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;



        PrivateDependencyModuleNames.AddRange(
            new string[]
			{
                "Engine",
                "Core",
                "CoreUObject"
            }
        );
    }
}