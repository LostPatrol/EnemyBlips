// Link the editor APIs used to create and cook the blip assets.
using UnrealBuildTool;

public class FSD : ModuleRules
{
    // Keep authoring dependencies in the editor target.
    public FSD(ReadOnlyTargetRules target) : base(target)
    {
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "AssetRegistry",
            "AIModule", "BlueprintGraph", "KismetCompiler", "MeshDescription", "StaticMeshDescription"
        });
    }
}
