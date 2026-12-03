#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Simulation/ABSquadState.h"
#include "ABSquadActor.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;

// Dessine une escouade : une instance de mesh par soldat vivant, l'officier,
// et une étiquette au-dessus (type, état, moral).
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
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor OfficerColor = FLinearColor(1.f, 0.8f, 0.1f);

	// Vitesse à laquelle les soldats rejoignent leur place (cm/s).
	UPROPERTY(EditAnywhere, Category = "Visuel") float SoldierCatchUpSpeed = 400.f;

	// Afficher l'étiquette au-dessus de l'escouade (type, état, moral).
	UPROPERTY(EditAnywhere, Category = "Visuel") bool bShowLabel = true;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Soldiers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Officer;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> OfficerMaterial;

private:
	void RebuildInstances(int32 Count);
	void UpdateLabel(const FABSquadState& S);
	void OnVolley(int32 ShooterId, int32 TargetId);

	int32 SquadId = INDEX_NONE;
	int32 Team = 0;
	EABSquadMode ShownMode = EABSquadMode::Deployed;
	TArray<FVector> CurrentPositions;	// position affichée de chaque soldat
	TArray<FVector2D> Jitter;			// petit décalage fixe par soldat, pour ne pas avoir l'air robotique
	TArray<FVector2D> SlotsScratch;
	FDelegateHandle VolleyHandle;
};
