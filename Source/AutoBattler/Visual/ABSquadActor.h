#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABSquadActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// Dessine une escouade : une instance de mesh par soldat vivant.
// Ne contient aucune règle de jeu : il lit l'état dans UABBattleSubsystem.
UCLASS()
class AUTOBATTLER_API AABSquadActor : public AActor
{
	GENERATED_BODY()

public:
	AABSquadActor();

	void Init(int32 InSquadId, int32 InTeam);

	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor TeamColor0 = FLinearColor(0.1f, 0.25f, 0.9f);
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor TeamColor1 = FLinearColor(0.85f, 0.1f, 0.1f);

	// Vitesse à laquelle les soldats rejoignent leur place (cm/s).
	UPROPERTY(EditAnywhere, Category = "Visuel") float SoldierCatchUpSpeed = 400.f;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Soldiers;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;

private:
	void RebuildInstances(int32 Count);

	int32 SquadId = INDEX_NONE;
	int32 Team = 0;
	TArray<FVector> CurrentPositions;	// position affichée de chaque soldat
	TArray<FVector2D> Jitter;			// petit décalage fixe par soldat, pour ne pas avoir l'air robotique
	TArray<FVector2D> SlotsScratch;
};
