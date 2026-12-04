using UnrealBuildTool;

public class AutoBattler : ModuleRules
{
	public AutoBattler(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Le code est rangé en sous-dossiers (Data/, Game/, Simulation/, Visual/) sans Public/Private.
		// On ajoute la racine du module aux chemins d'include pour que #include "Data/ABOrders.h"
		// fonctionne, y compris dans les fichiers .gen.cpp générés par Unreal.
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore",
			"EnhancedInput", "UMG", "GameplayTags", "ProceduralMeshComponent"
		});
	}
}
