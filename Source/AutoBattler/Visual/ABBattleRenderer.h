#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABBattleRenderer.generated.h"

class UInstancedStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UABBattleSubsystem;
struct FABSoldier;
struct FABSquadState;

// L'afficheur central : dessine TOUTE la bataille (soldats, officiers, fuyards, morts, boucliers,
// lances, flèches, pavois, étiquettes). Un seul par monde, créé par UABBattleSubsystem.
//
// Principe : une liste d'instances par couple (forme, couleur), partagée par toutes les troupes.
// Le nombre d'appels de rendu ne dépend donc plus du nombre de troupes ni de soldats, seulement
// du nombre de formes et de couleurs différentes (une dizaine). Les instances sont mises à jour
// en place à chaque image, sans être recréées.
//
// Les gestes (marche, frappe, recul, chute) sont calculés ici, à partir de l'état de la simulation :
// ils sont purement visuels et ne changent jamais le résultat de la bataille.
// Ne contient aucune règle de jeu : il lit l'état dans UABBattleSubsystem.
UCLASS()
class AUTOBATTLER_API AABBattleRenderer : public AActor
{
	GENERATED_BODY()

public:
	AABBattleRenderer();

	virtual void Tick(float DeltaSeconds) override;

	// Hauteur du sol (cm), prise sur la zone de déploiement.
	float GroundZ = 0.f;

	// Temps passé à préparer l'affichage à la dernière image (ms), pour le test de charge.
	float GetLastUpdateMs() const { return LastUpdateMs; }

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

	// Afficher les étiquettes au-dessus des troupes.
	UPROPERTY(EditAnywhere, Category = "Visuel") bool bShowLabels = true;
	// Afficher les gestes (marche, frappe, recul, chute).
	UPROPERTY(EditAnywhere, Category = "Visuel") bool bAnimate = true;

private:
	// Une liste d'instances : une forme, une couleur, toutes les troupes confondues.
	struct FBucket
	{
		TObjectPtr<UInstancedStaticMeshComponent> Comp;
		TArray<FTransform> Transforms;	// rempli à chaque image
	};

	// Ce dont l'afficheur se souvient pour animer un soldat (purement visuel).
	struct FSoldierAnim
	{
		float WalkPhase = 0.f;		// avance avec la distance parcourue
		float FallStart = -1.f;		// moment (temps de bataille) où il est tombé, -1 = debout
		bool bWasFallen = false;
	};

	// Les listes d'instances d'une troupe (selon sa forme et son camp).
	struct FSquadBuckets
	{
		int32 Fighters = INDEX_NONE;
		int32 Officers = INDEX_NONE;
		int32 Fleeing = INDEX_NONE;
		int32 Dead = INDEX_NONE;
	};

	int32 GetBucket(UStaticMesh* Mesh, const FLinearColor& Color, bool bShadow);
	void Flush(FBucket& Bucket);
	void RebuildSquadCache(const UABBattleSubsystem& Battle);
	void OnBattleReset();
	void DrawSoldier(const UABBattleSubsystem& Battle, const FABSquadState& Squad, const FABSoldier& S, float Alpha, float Now, float DeltaSeconds);
	void DrawProjectilesAndPavises(const UABBattleSubsystem& Battle, float Alpha);
	void UpdateLabels(const UABBattleSubsystem& Battle);
	void DrawVision(const UABBattleSubsystem& Battle, const FABSoldier& S, const FVector& At) const;
	void ShowStats(const UABBattleSubsystem& Battle) const;

	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> BucketComponents;	// pour que le ramasse-miettes les garde
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> Labels;					// une par troupe
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;

	TArray<FBucket> Buckets;
	TMap<TPair<UStaticMesh*, uint32>, int32> BucketIndex;
	TArray<FSquadBuckets> SquadBuckets;
	TArray<FSoldierAnim> Anims;
	TArray<FString> LabelTexts;		// dernier texte de chaque étiquette
	int32 ShieldBucket = INDEX_NONE;
	int32 SpearBucket = INDEX_NONE;
	int32 ArrowBucket = INDEX_NONE;
	float LastUpdateMs = 0.f;
	bool bBound = false;
};
