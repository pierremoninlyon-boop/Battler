#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABSquadActor.generated.h"

class UInstancedStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;
struct FABSoldier;

// Dessine une troupe : chaque soldat à sa position, l'officier (doré), les boucliers,
// les fuyards (ternes), les morts (couchés), les flèches tirées par la troupe, et une étiquette au-dessus.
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
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor DeadColor = FLinearColor(0.15f, 0.12f, 0.1f);
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor ShieldColor = FLinearColor(0.45f, 0.3f, 0.15f);
	// Flèches grossies et en couleur vive pour bien les voir de loin (une vraie flèche fait ~1 cm d'épaisseur).
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor ArrowColor = FLinearColor(1.f, 0.85f, 0.f);
	UPROPERTY(EditAnywhere, Category = "Visuel") float ArrowThickness = 15.f;	// cm
	UPROPERTY(EditAnywhere, Category = "Visuel") float ArrowLength = 150.f;	// cm
	// Lances des lanciers : levées (droites au-dessus de la tête) ou couchées (pointées devant, à hauteur de poitrine).
	UPROPERTY(EditAnywhere, Category = "Visuel") FLinearColor SpearColor = FLinearColor(0.55f, 0.35f, 0.15f);
	UPROPERTY(EditAnywhere, Category = "Visuel") float SpearLength = 350.f;		// cm
	UPROPERTY(EditAnywhere, Category = "Visuel") float SpearThickness = 8.f;		// cm, grossi pour être vu de loin

	// Afficher l'étiquette au-dessus de la troupe.
	UPROPERTY(EditAnywhere, Category = "Visuel") bool bShowLabel = true;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Fighters;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Officers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Fleeing;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Dead;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Shields;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Arrows;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Spears;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;

private:
	UMaterialInstanceDynamic* MakeMaterial(const FLinearColor& Color);
	void SetupInstances(UInstancedStaticMeshComponent* Comp, UStaticMesh* Mesh, const FLinearColor& Color);
	void UpdateLabel();
	void DrawVision(const FABSoldier& S, const FVector& At) const;

	int32 SquadId = INDEX_NONE;
	int32 Team = 0;

	// Tampons réutilisés à chaque image.
	TArray<FTransform> FighterTransforms;
	TArray<FTransform> OfficerTransforms;
	TArray<FTransform> FleeingTransforms;
	TArray<FTransform> DeadTransforms;
	TArray<FTransform> ShieldTransforms;
	TArray<FTransform> ArrowTransforms;
	TArray<FTransform> SpearTransforms;
};
