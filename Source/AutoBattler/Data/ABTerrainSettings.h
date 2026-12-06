#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ABTerrainSettings.generated.h"

// Les types de sol. L'ordre est celui du tableau Soils des réglages.
UENUM(BlueprintType)
enum class EABSoil : uint8
{
	Prairie		UMETA(DisplayName = "Prairie"),
	Field		UMETA(DisplayName = "Champ labouré"),
	Scrub		UMETA(DisplayName = "Broussailles"),
	Mud			UMETA(DisplayName = "Boue"),
	LightForest	UMETA(DisplayName = "Forêt claire"),
	DenseForest	UMETA(DisplayName = "Forêt dense"),
	Road		UMETA(DisplayName = "Route"),		// pas encore générée
	Count		UMETA(Hidden)
};

// Les valeurs de jeu d'un sol (une ligne de la table).
USTRUCT(BlueprintType)
struct FABSoilType
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Name;
	// Part de la vitesse de marche (1 = 100 %).
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Speed = 1.f;
	// Multiplicateur de la fatigue de marche.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Fatigue = 1.f;
	// Multiplicateur de l'espacement voulu en formation (pas encore utilisé).
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Spacing = 1.f;
	// Part de la vue qui s'éteint par case de 2 m traversée (1 = vue totalement coupée en une case). Compte sous la cime des arbres.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SightBlock = 0.f;
	// Chance qu'une flèche soit arrêtée (feuillage, branches) par case de 2 m traversée sous la cime.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ArrowStop = 0.f;
	// Couleur du sol 3D.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Color = FLinearColor(0.25f, 0.45f, 0.15f);
};

// Tous les réglages du terrain, au même endroit (Miscellaneous → Data Asset → ABTerrainSettings).
// Sans asset, ce sont les valeurs ci-dessous qui servent. Distances en cm (100 = 1 m).
UCLASS(BlueprintType)
class AUTOBATTLER_API UABTerrainSettings : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UABTerrainSettings();

	// ---------- Carte ----------
	// Côté minimal de la carte carrée (cm). Elle grandit si les zones de déploiement ne tiennent pas dedans.
	UPROPERTY(EditAnywhere, Category = "Carte") float MapSide = 30000.f;
	// Marge autour des zones de déploiement quand la carte doit grandir (cm).
	UPROPERTY(EditAnywhere, Category = "Carte") float MapMargin = 4000.f;

	// ---------- Relief ----------
	// Amplitude du relief, collines et vallées (cm). Elle est tirée au hasard entre MinReliefShare et 1 de cette valeur à chaque carte.
	UPROPERTY(EditAnywhere, Category = "Relief") float HillHeight = 3500.f;
	UPROPERTY(EditAnywhere, Category = "Relief", meta = (ClampMin = "0", ClampMax = "1")) float MinReliefShare = 0.25f;
	// Distance entre deux collines (cm).
	UPROPERTY(EditAnywhere, Category = "Relief") float HillWavelength = 16000.f;
	// Les zones de déploiement sont plates ; le sol remonte progressivement sur cette distance (cm).
	UPROPERTY(EditAnywhere, Category = "Relief") float FlatBlend = 4000.f;

	// ---------- Relief anguleux, plateaux et falaises ----------
	// Part de crêtes et de ravins (bruit « en arête ») mélangée aux collines douces : 0 = tout doux, 1 = tout en arêtes.
	UPROPERTY(EditAnywhere, Category = "Falaises", meta = (ClampMin = "0", ClampMax = "1")) float RidgeShare = 0.5f;
	// Petites bosses du sol (cm) et leur distance (cm) : casse l'aspect lisse.
	UPROPERTY(EditAnywhere, Category = "Falaises") float RoughHeight = 60.f;
	UPROPERTY(EditAnywhere, Category = "Falaises") float RoughWavelength = 1200.f;
	// Plateaux : hauteur d'une marche (cm), nombre maximal de marches, distance entre plateaux (cm).
	// Les plateaux sont séparés par des falaises. 0 marche = pas de plateau.
	UPROPERTY(EditAnywhere, Category = "Falaises") float TerraceStep = 450.f;
	UPROPERTY(EditAnywhere, Category = "Falaises") int32 TerraceLevels = 3;
	UPROPERTY(EditAnywhere, Category = "Falaises") float TerraceWavelength = 14000.f;
	// Part de la hauteur où se fait la marche entre deux plateaux (petit = falaise nette).
	UPROPERTY(EditAnywhere, Category = "Falaises", meta = (ClampMin = "0.005", ClampMax = "0.5")) float TerraceSharpness = 0.03f;
	// Pente (hauteur / distance) à partir de laquelle le sol est une falaise : vitesse très réduite, rocher à l'écran, ni forêt ni champ.
	UPROPERTY(EditAnywhere, Category = "Falaises") float CliffSlope = 1.2f;
	// Part de la vitesse gardée au bord de la falaise (pente = CliffSlope), à pied et à cheval. La perte est graduelle : elle commence à SteepSlope.
	UPROPERTY(EditAnywhere, Category = "Falaises") float CliffSpeedFoot = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Falaises") float CliffSpeedMounted = 0.4f;
	// Routes : un chemin de pente douce relie les zones de déploiement et perce les falaises (le sol est aplani le long du chemin).
	UPROPERTY(EditAnywhere, Category = "Routes") bool bRoads = true;
	// Pente maximale de la route (hauteur / distance), demi-largeur de la route (cases de 2 m) et largeur des talus (cases).
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadMaxSlope = 0.12f;
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadHalfWidthCells = 1.2f;
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadBlendCells = 3.5f;
	// Hors combat, une troupe prend la route si elle y gagne au moins cette part de temps (0,1 = 10 %), et la cherche jusqu'à cette distance (cm).
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadMinGain = 0.1f;
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadSeekRadius = 12000.f;
	// À quelle distance le long de la route on vise le point suivant (cm).
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadLookAhead = 2400.f;
	// À quel point le tracé évite les pentes (plus grand = route plus longue mais plus plate).
	UPROPERTY(EditAnywhere, Category = "Routes") float RoadSlopePenalty = 6.f;
	// Couleur du rocher des falaises.
	UPROPERTY(EditAnywhere, Category = "Falaises") FLinearColor RockColor = FLinearColor(0.32f, 0.29f, 0.25f);

	// ---------- Effet de la pente ----------
	// Pente (hauteur / distance) qui compte comme « forte ».
	UPROPERTY(EditAnywhere, Category = "Pente") float SteepSlope = 0.5f;
	// En montée forte : part de vitesse perdue, et fatigue en plus (0,3 = −30 % ; 1 = fatigue ×2).
	UPROPERTY(EditAnywhere, Category = "Pente") float UphillSpeedLoss = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Pente") float UphillFatigue = 1.f;
	// En descente forte : part de vitesse perdue (sans surcoût de fatigue).
	UPROPERTY(EditAnywhere, Category = "Pente") float DownhillSpeedLoss = 0.1f;

	// ---------- Répartition des sols ----------
	// Un bruit entre 0 et 1 décide du sol : au-dessus de chaque seuil, on passe au sol suivant.
	UPROPERTY(EditAnywhere, Category = "Sols") float SoilWavelength = 9000.f;
	UPROPERTY(EditAnywhere, Category = "Sols") float FieldAbove = 0.52f;
	UPROPERTY(EditAnywhere, Category = "Sols") float ScrubAbove = 0.60f;
	UPROPERTY(EditAnywhere, Category = "Sols") float LightForestAbove = 0.66f;
	UPROPERTY(EditAnywhere, Category = "Sols") float DenseForestAbove = 0.74f;
	// Pas de champ ni de broussailles sur une pente plus forte que ça.
	UPROPERTY(EditAnywhere, Category = "Sols") float MaxFieldSlope = 0.2f;
	// Boue : dans les creux (sous −cette part de l’amplitude) où un second bruit dépasse MudNoise.
	UPROPERTY(EditAnywhere, Category = "Sols") float MudLowShare = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Sols") float MudNoise = 0.6f;

	// ---------- Arbres ----------
	// Arbres par case (2 m × 2 m) en forêt dense, et probabilité d'un arbre par case en forêt claire.
	UPROPERTY(EditAnywhere, Category = "Arbres") float DenseTreesPerCell = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Arbres") float LightTreesPerCell = 0.12f;
	// Hauteur moyenne d'un arbre (cm), puis rayon du tronc.
	UPROPERTY(EditAnywhere, Category = "Arbres") float TreeHeight = 800.f;
	UPROPERTY(EditAnywhere, Category = "Arbres") float TrunkRadius = 30.f;
	// Un soldat ne passe pas à moins de cette distance (cm) du centre d'un tronc (tronc + corps).
	UPROPERTY(EditAnywhere, Category = "Arbres") float TreeCollideRadius = 55.f;
	// Part de leur vitesse que les chevaux gardent en forêt (claire ou dense) : ils peuvent y passer, mais très lentement.
	UPROPERTY(EditAnywhere, Category = "Arbres") float MountedForestSpeed = 0.3f;

	// La table des sols, dans l'ordre de EABSoil.
	UPROPERTY(EditAnywhere, Category = "Sols") TArray<FABSoilType> Soils;

	// ---------- Vue et flèches ----------
	// Le relief et la forêt coupent-ils la vue ? (la vue du soldat reste un cône ; ceci s'ajoute)
	UPROPERTY(EditAnywhere, Category = "Vue et flèches") bool bTerrainBlocksSight = true;
	// Hauteur des yeux au-dessus du sol (cm), pour voir par-dessus une bosse ou à travers un creux.
	UPROPERTY(EditAnywhere, Category = "Vue et flèches") float SightEyeHeight = 170.f;
	// Les troncs d'arbres arrêtent-ils les flèches (collision physique) et le feuillage les ralentit-il (chance par case) ?
	UPROPERTY(EditAnywhere, Category = "Vue et flèches") bool bTreesStopArrows = true;

	// ---------- Affichage ----------
	// Direction d'où vient la lumière du sol 3D (ombrage des pentes).
	UPROPERTY(EditAnywhere, Category = "Affichage") FVector SunDirection = FVector(-0.4f, -0.3f, 0.85f);
	// Au plus ce nombre de carrés par côté dans le maillage (au-delà, on regroupe des cases).
	UPROPERTY(EditAnywhere, Category = "Affichage") int32 MaxMeshQuads = 300;

	const FABSoilType& SoilOf(EABSoil Soil) const;
};
