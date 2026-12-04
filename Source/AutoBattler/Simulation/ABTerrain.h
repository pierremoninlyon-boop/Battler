#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/ABTerrainSettings.h"
#include "ABTerrain.generated.h"

class AABDeploymentZone;
class UProceduralMeshComponent;

// Une case du terrain (2 m × 2 m), en données brutes. Les champs Eau, Obstacle, Solidité et Camp
// sont réservés pour les étapes suivantes (eau, obstacles destructibles, pieux).
struct FABTerrainCell
{
	int16 Height = 0;		// altitude du sol au centre de la case (cm)
	uint8 Soil = 0;			// EABSoil
	uint8 Water = 0;		// profondeur d'eau (dm), 0 = sec
	uint8 Obstacle = 0;		// type d'obstacle, 0 = aucun
	uint8 Solidity = 0;		// points restants de l'obstacle
	uint8 Camp = 0;			// réservé : propriétaire des pieux, zone de déploiement
	uint8 Pad = 0;
};

// L'image 3D du sol : un maillage low poly construit depuis la grille, coloré par type de sol.
// Elle ne sert qu'à l'affichage : la simulation ne la lit jamais.
UCLASS()
class AUTOBATTLER_API AABTerrainMesh : public AActor
{
	GENERATED_BODY()

public:
	AABTerrainMesh();

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Mesh;
};

// Le terrain de la bataille : une grille unique de cases de 2 m, générée depuis une graine
// (la même graine redonne la même carte). La simulation lit la grille ; rien d'autre ne la modifie.
UCLASS()
class AUTOBATTLER_API UABTerrainSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr float CellSize = 200.f;	// cm

	// Génère la carte autour des zones de déploiement (qui restent plates) et construit le sol 3D.
	// Réglages nuls = valeurs par défaut. RefZ : altitude monde du niveau 0 de la grille.
	void Generate(int32 Seed, const UABTerrainSettings* InSettings, const TArray<const AABDeploymentZone*>& Zones, float RefZ);
	// Supprime la carte : le sol redevient plat (hauteur 0, prairie).
	void Clear();

	bool HasTerrain() const { return Width > 0; }
	float GetReferenceZ() const { return ReferenceZ; }
	const UABTerrainSettings* GetSettings() const { return Settings; }

	// Altitude du sol (cm au-dessus du niveau 0), interpolée entre les centres des cases. 0 sans carte.
	float GetHeight(const FVector2D& P) const;
	// Pente du sol (hauteur / distance) en avançant de Distance dans la direction Dir (vecteur unité).
	float GetSlope(const FVector2D& P, const FVector2D& Dir, float Distance) const;
	const FABTerrainCell* GetCell(const FVector2D& P) const;
	// Le sol de la case (prairie sans carte).
	const FABSoilType& GetSoilType(const FVector2D& P) const;

	int32 GetWidth() const { return Width; }
	int32 GetHeightCells() const { return Height; }

private:
	void BuildMesh(const TArray<const AABDeploymentZone*>& Zones);

	UPROPERTY() TObjectPtr<const UABTerrainSettings> Settings;
	UPROPERTY() TObjectPtr<UABTerrainSettings> DefaultSettings;
	UPROPERTY() TObjectPtr<AABTerrainMesh> MeshActor;
	UPROPERTY() TObjectPtr<UMaterialInterface> VertexColorMaterial;

	TArray<FABTerrainCell> Cells;
	FVector2D Origin = FVector2D::ZeroVector;	// coin de la carte (cm)
	int32 Width = 0;
	int32 Height = 0;
	float ReferenceZ = 0.f;
};
