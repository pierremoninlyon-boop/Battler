#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABBattleSetup.generated.h"

class UABArmyPreset;
class AABDeploymentZone;
class UABBehaviorTuning;
class UABTerrainSettings;

// Prépare la bataille : trouve (ou crée) les zones, pose les deux armées.
// Pose-le dans ta map pour choisir les armées ; s'il n'y en a pas, le GameMode en crée un
// avec l'armée de démonstration des deux côtés.
UCLASS()
class AUTOBATTLER_API AABBattleSetup : public AActor
{
	GENERATED_BODY()

public:
	AABBattleSetup();

	// Vides = armée de démonstration créée en code.
	UPROPERTY(EditAnywhere, Category = "Bataille") TObjectPtr<UABArmyPreset> PlayerArmy;
	UPROPERTY(EditAnywhere, Category = "Bataille") TObjectPtr<UABArmyPreset> EnemyArmy;

	// Vides = les zones de la map, ou des zones créées automatiquement.
	UPROPERTY(EditAnywhere, Category = "Bataille") TObjectPtr<AABDeploymentZone> PlayerZone;
	UPROPERTY(EditAnywhere, Category = "Bataille") TObjectPtr<AABDeploymentZone> EnemyZone;

	// Distance entre les centres des deux zones créées automatiquement (cm).
	UPROPERTY(EditAnywhere, Category = "Bataille") float AutoZoneDistance = 20000.f;

	UPROPERTY(EditAnywhere, Category = "Bataille") int32 Seed = 1;

	// Réglages du combat (Data Asset ABBehaviorTuning). Vide = valeurs par défaut.
	UPROPERTY(EditAnywhere, Category = "Bataille") TObjectPtr<UABBehaviorTuning> Tuning;

	// Terrain : relief et sols générés depuis la graine (Data Asset ABTerrainSettings, vide = valeurs par défaut).
	// Décoché = sol plat, comme avant. Commande console : « ab.Terrain 0 » ou « ab.Terrain 1 ».
	UPROPERTY(EditAnywhere, Category = "Terrain") bool bUseTerrain = true;
	UPROPERTY(EditAnywhere, Category = "Terrain") TObjectPtr<UABTerrainSettings> TerrainSettings;

	// Test de charge : chaque armée est copiée N fois côte à côte (1 = l'armée normale).
	// Touche B pour faire défiler 1, 2, 5, 10, 20, 40 ; commande console « ab.Charge N » pour un nombre précis.
	UPROPERTY(EditAnywhere, Category = "Test de charge", meta = (ClampMin = "1")) int32 StressCopies = 1;
	// Écart entre deux copies, sur le côté (cm).
	UPROPERTY(EditAnywhere, Category = "Test de charge") float StressCopySpacing = 10000.f;

	void Redeploy(bool bNewSeed);
	// Change le nombre de copies et redéploie.
	void SetStressCopies(int32 Copies);
	void CycleStressCopies();
	void StartBattle();
	// Active ou coupe le terrain et redéploie.
	void SetUseTerrain(bool bUse);

	static AABBattleSetup* Find(const UObject* WorldContext);

protected:
	virtual void BeginPlay() override;

private:
	void EnsureZones();
	void OnBattleEnded(int32 WinnerTeam);
	// L'armée telle qu'elle sera déployée : la source, ou ses copies pour le test de charge.
	const UABArmyPreset* ArmyToDeploy(const UABArmyPreset* Source, TObjectPtr<UABArmyPreset>& Cache);

	UPROPERTY() TObjectPtr<UABArmyPreset> DemoPlayerArmy;
	UPROPERTY() TObjectPtr<UABArmyPreset> DemoEnemyArmy;
	UPROPERTY() TObjectPtr<UABArmyPreset> StressPlayerArmy;
	UPROPERTY() TObjectPtr<UABArmyPreset> StressEnemyArmy;
};
