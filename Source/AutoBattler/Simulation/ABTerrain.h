#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/ABTerrainSettings.h"
#include "ABTerrain.generated.h"

class AABDeploymentZone;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;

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

// Un arbre : position et taille (1 = taille moyenne). Les arbres ne sont pas dans la grille :
// ils sont rangés case par case (voir UABTerrainSubsystem::Trees), seulement en forêt.
struct FABTree
{
	FVector2D Pos = FVector2D::ZeroVector;
	float Scale = 1.f;
};

// L'image 3D du terrain : le sol (un maillage low poly, une section par type de sol) et les arbres
// (instances groupées). Elle ne sert qu'à l'affichage : la simulation ne la lit jamais.
UCLASS()
class AUTOBATTLER_API AABTerrainMesh : public AActor
{
	GENERATED_BODY()

public:
	AABTerrainMesh();

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trunks;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Crowns;
};

// Le terrain de la bataille : une grille unique de cases de 2 m, générée depuis une graine
// (la même graine redonne la même carte). La simulation lit la grille ; rien d'autre ne la modifie.
UCLASS()
class AUTOBATTLER_API UABTerrainSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr float CellSize = 200.f;	// cm

	// Génère la carte autour des zones de déploiement (qui restent plates) et construit l'image 3D.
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
	// Ce point est-il en forêt (claire ou dense) ?
	bool IsForest(const FVector2D& P) const;
	// Éloigne le point des troncs d'arbres plus proches que Radius (cm).
	FVector2D PushOutOfTrees(const FVector2D& P, float Radius) const;

	// Part de la vitesse gardée sur une falaise en avançant dans la direction Dir (1 = pas de falaise).
	float CliffSpeedFactor(const FVector2D& P, const FVector2D& Dir, bool bMounted) const;
	// Temps relatif (distance / vitesse) pour aller de A à B en ligne droite : sol, pente et falaises (sans la forêt d'arbres ni les ennemis).
	float PathTime(const FVector2D& A, const FVector2D& B, bool bMounted) const;
	// Hors combat : faut-il passer par une route pour aller de From à To ? Si oui, renvoie vrai et le prochain point à viser
	// (la route la plus proche, puis quelques mètres plus loin le long d'elle). Sinon faux : on va droit au but.
	bool RoadWaypoint(const FVector2D& From, const FVector2D& To, bool bMounted, FVector2D& OutWaypoint) const;

	// Un point à hauteur d'œil voit-il l'autre ? Le relief le coupe (bosse au-dessus de la ligne de vue) et la forêt
	// l'éteint peu à peu (SightBlock des sols traversés, sous la cime des arbres). Vrai sans carte.
	bool HasLineOfSight(const FVector2D& From, const FVector2D& To) const;
	// Le premier tronc d'arbre touché par le segment A→B (cm, Z = altitude monde moins ReferenceZ ignorée : même repère que GetHeight).
	// Renvoie vrai et OutT dans [0, 1] si un tronc est touché.
	bool SegmentHitsTree(const FVector& A, const FVector& B, float& OutT) const;
	// Chance cumulée d'arrêt d'une flèche par le feuillage entre A et B (0 hors forêt ou au-dessus de la cime).
	float ArrowStopChance(const FVector& A, const FVector& B) const;

	// Coin de la carte (cm) et taille (cases de 2 m).
	FVector2D GetOrigin() const { return Origin; }
	int32 GetWidth() const { return Width; }
	int32 GetHeightCells() const { return Height; }

private:
	void BuildMesh();
	void BuildTrees();

	UPROPERTY() TObjectPtr<const UABTerrainSettings> Settings;
	UPROPERTY() TObjectPtr<UABTerrainSettings> DefaultSettings;
	UPROPERTY() TObjectPtr<AABTerrainMesh> MeshActor;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;

	TArray<FABTerrainCell> Cells;
	// Les routes générées : chaque route est la liste des centres de cases, d'un bout à l'autre.
	TArray<TArray<FVector2D>> RoadPaths;
	// Les arbres, rangés case par case : ceux de la case k sont Trees[TreeStart[k]] à Trees[TreeStart[k + 1] - 1].
	TArray<FABTree> Trees;
	TArray<int32> TreeStart;
	FVector2D Origin = FVector2D::ZeroVector;	// coin de la carte (cm)
	int32 Width = 0;
	int32 Height = 0;
	float ReferenceZ = 0.f;
};
