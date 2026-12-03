#pragma once

#include "CoreMinimal.h"
#include "ABEquipment.generated.h"

class UABTroopData;
struct FABSoldier;

// =====================================================================
// Équipement : zones du corps, armure, armes, boucliers, pavois.
// Règles de Pierre (3 décembre, document « Équipement, armure et coups ») :
//  - chaque zone du corps a un seul score d'armure, de 0 à 75. Pas de couches ni de matériaux :
//    l'apparence des pièces sera plus tard piochée dans un répertoire selon ce score (purement visuel) ;
//  - chaque soldat tire son armure autour de la moyenne de sa troupe (× qualité, ± écart) : aucun n'est pareil ;
//  - une arme, c'est d'abord sa taille, qui donne son allonge. Épée, masse et hache ne sont que des modificateurs ;
//  - bocle, targe et écu ajoutent de l'armure face à l'attaquant ; le pavois est une petite barricade contre les projectiles.
// =====================================================================

UENUM(BlueprintType)
enum class EABBodyZone : uint8
{
	Head	UMETA(DisplayName = "Tête"),
	Torso	UMETA(DisplayName = "Torse"),
	Arms	UMETA(DisplayName = "Bras"),
	Legs	UMETA(DisplayName = "Jambes"),
	Count	UMETA(Hidden)
};
constexpr int32 ABZoneCount = static_cast<int32>(EABBodyZone::Count);

// La taille d'une arme : c'est elle qui compte (son allonge).
UENUM(BlueprintType)
enum class EABWeaponSize : uint8
{
	Short		UMETA(DisplayName = "Courte"),			// dague, coutelas
	OneHand		UMETA(DisplayName = "Une main"),		// épée, masse, hache d'arme
	TwoHand		UMETA(DisplayName = "Deux mains"),		// épée longue, grande hache
	Polearm		UMETA(DisplayName = "Hast"),			// vouge, bec de corbin, guisarme
	Spear		UMETA(DisplayName = "Lance"),			// lance, pique
	Count		UMETA(Hidden)
};

// Ce qui est au bout de l'arme : un simple modificateur.
UENUM(BlueprintType)
enum class EABWeaponHead : uint8
{
	Plain	UMETA(DisplayName = "Sans modificateur"),	// lance, pique, dague
	Sword	UMETA(DisplayName = "Épée"),				// frappe plus vite, pare mieux de face
	Mace	UMETA(DisplayName = "Masse"),				// abîme plus l'armure (bec de corbin compris)
	Axe		UMETA(DisplayName = "Hache")				// use plus les boucliers, blesse plus (vouge, grande hache)
};

UENUM(BlueprintType)
enum class EABShieldType : uint8
{
	None	UMETA(DisplayName = "Aucun"),
	Buckler	UMETA(DisplayName = "Bocle"),
	Targe	UMETA(DisplayName = "Targe"),
	Ecu		UMETA(DisplayName = "Écu")
};

// Une arme possible pour une troupe, avec son poids dans le tirage.
USTRUCT(BlueprintType)
struct FABWeaponOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EABWeaponSize Size = EABWeaponSize::OneHand;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EABWeaponHead Head = EABWeaponHead::Sword;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
};

// Un pavois posé au sol. Il n'arrête que les projectiles et ne bloque pas le passage ;
// un ennemi au contact le renverse, et n'importe qui peut le relever ou l'emporter.
USTRUCT(BlueprintType)
struct FABPavise
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FVector2D Position = FVector2D::ZeroVector;
	UPROPERTY(BlueprintReadOnly) float Facing = 0.f;		// degrés : vers où il protège
	UPROPERTY(BlueprintReadOnly) float Solidity = 150.f;	// 0 : brisé
	UPROPERTY(BlueprintReadOnly) bool bStanding = true;		// renversé : ne protège plus jusqu'à ce qu'on le relève
	UPROPERTY(BlueprintReadOnly) bool bOnGround = true;		// faux : repris sur le dos de quelqu'un (l'entrée est réutilisée)
	UPROPERTY(BlueprintReadOnly) int32 Team = 0;			// le camp qui l'a posé
	UPROPERTY(BlueprintReadOnly) int32 SquadId = INDEX_NONE;	// la troupe qui l'a posé (affichage)
};

// --- Tables C++ (pas besoin de réflexion Unreal) ---

struct FABWeaponSizeStats
{
	const TCHAR* Name;
	float Reach;			// cm : distance de frappe, en plus du corps
	bool bShieldAllowed;	// se manie d'une main : un bouclier reste possible
};

struct FABShieldStats
{
	const TCHAR* Name;
	float Armor;			// ajouté à la tête, au torse et aux bras, face à l'attaquant
	float LegsArmor;		// ajouté aux jambes (l'écu descend plus bas)
	float Weight;			// points de poids (1 point = 1 % de vitesse en moins)
	float Solidity;			// ce qu'il encaisse avant de casser
	float HalfSize;			// cm : demi-taille de l'objet réel (flèches, affichage)
};

namespace ABEquipment
{
	const FABWeaponSizeStats& Size(EABWeaponSize Size);
	const FABShieldStats& Shield(EABShieldType Type);
	const TCHAR* HeadName(EABWeaponHead Head);
	const TCHAR* ZoneName(EABBodyZone Zone);

	// Aucune zone n'est jamais couverte au-delà : il reste toujours des failles.
	constexpr float MaxArmor = 75.f;

	// Pavois : protection de dos quand il est porté, solidité, poids, taille de l'objet posé.
	constexpr float PaviseBackArmor = 40.f;
	constexpr float PaviseSolidity = 150.f;
	constexpr float PaviseWeight = 4.f;
	constexpr float PaviseHalfWidth = 45.f;
	constexpr float PaviseHeight = 140.f;

	// Équipe un soldat au déploiement : armure de chaque zone, arme, bouclier, pavois.
	// OutSummary : ce qu'il a tiré, pour le journal.
	void Outfit(const UABTroopData& Troop, FRandomStream& Rng, FABSoldier& S, FString& OutSummary);

	// Poids porté (points : 1 point = 1 % de vitesse en moins). Somme des armures ÷ 10, plus bouclier et pavois.
	float Weight(const FABSoldier& S);
}
