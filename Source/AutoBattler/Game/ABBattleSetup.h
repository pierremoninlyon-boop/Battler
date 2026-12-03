#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABBattleSetup.generated.h"

class UABArmyPreset;
class AABDeploymentZone;
class UABBehaviorTuning;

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

	void Redeploy(bool bNewSeed);
	void StartBattle();

	static AABBattleSetup* Find(const UObject* WorldContext);

protected:
	virtual void BeginPlay() override;

private:
	void EnsureZones();
	void OnBattleEnded(int32 WinnerTeam);

	UPROPERTY() TObjectPtr<UABArmyPreset> DemoPlayerArmy;
	UPROPERTY() TObjectPtr<UABArmyPreset> DemoEnemyArmy;
};
