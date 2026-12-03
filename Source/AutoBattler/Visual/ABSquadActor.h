#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABSquadActor.generated.h"

class UInstancedStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;
struct FABSoldier;

// Dessine une troupe : chaque soldat à sa position, l'officier (doré), le porte-étendard (blanc),
// les fuyards (ternes), les morts (couchés), et une étiquette au-dessus.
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
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor StandardColor = FLinearColor(0.95f, 0.95f, 0.95f);
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor DeadColor = FLinearColor(0.15f, 0.12f, 0.1f);

	// Afficher l'étiquette au-dessus de la troupe.
	UPROPERTY(EditAnywhere, Category = "Visuel") bool bShowLabel = true;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Fighters;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Officers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Standards;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Fleeing;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Dead;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;

private:
	UMaterialInstanceDynamic* MakeMaterial(const FLinearColor& Color);
	void SetupInstances(UInstancedStaticMeshComponent* Comp, UStaticMesh* Mesh, const FLinearColor& Color);
	void UpdateLabel();
	void DrawVision(const FABSoldier& S, const FVector& At) const;
	void OnArrow(int32 ShooterId, int32 TargetId, bool bHit);

	int32 SquadId = INDEX_NONE;
	int32 Team = 0;
	FDelegateHandle ArrowHandle;

	// Tampons réutilisés à chaque image.
	TArray<FTransform> FighterTransforms;
	TArray<FTransform> OfficerTransforms;
	TArray<FTransform> StandardTransforms;
	TArray<FTransform> FleeingTransforms;
	TArray<FTransform> DeadTransforms;
};
