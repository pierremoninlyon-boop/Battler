#pragma once

#include "CoreMinimal.h"
#include "ABEquipment.generated.h"

class UABTroopData;

// =====================================================================
// Équipement : zones du corps, types de coups, matériaux d'armure, armes.
// Règles de Pierre (3 décembre) :
//  - le corps a 4 zones (tête, torse, bras, jambes), chacune avec son armure ;
//  - l'armure est faite de couches (gambison, maille, plates) qui s'additionnent et s'usent séparément ;
//  - chaque matériau protège plus ou moins selon le coup (taille, estoc, contondant) ;
//  - aucun soldat n'est équipé pareil : chacun achète ses pièces avec un budget (moyen ± écart)
//    en suivant la liste de priorités de sa troupe, avec un peu de hasard dans l'ordre.
//    L'arme principale de la troupe est toujours fournie ; le reste vient du budget.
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

UENUM(BlueprintType)
enum class EABDamageType : uint8
{
	Cut		UMETA(DisplayName = "Taille"),			// tranchant : épée de taille, hache
	Thrust	UMETA(DisplayName = "Estoc"),			// perçant : pointe d'épée, dague, lance, flèche
	Blunt	UMETA(DisplayName = "Contondant"),		// masse, maillet, marteau
	Count	UMETA(Hidden)
};
constexpr int32 ABDamageTypeCount = static_cast<int32>(EABDamageType::Count);

// Du plus intérieur au plus extérieur : c'est l'ordre dans lequel on porte les couches.
UENUM(BlueprintType)
enum class EABArmorMaterial : uint8
{
	Padded	UMETA(DisplayName = "Rembourré"),	// gambison, cale, chausses rembourrées
	Mail	UMETA(DisplayName = "Maille"),
	Plate	UMETA(DisplayName = "Plates")		// plates, brigandine, casques de fer
};

// Une couche d'armure portée sur une zone. Une pièce qui couvre plusieurs zones (un gambison couvre torse et bras)
// donne une couche par zone : un coup au bras n'use que la manche.
USTRUCT(BlueprintType)
struct FABArmorLayer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) EABBodyZone Zone = EABBodyZone::Torso;
	UPROPERTY(BlueprintReadOnly) EABArmorMaterial Material = EABArmorMaterial::Padded;
	UPROPERTY(BlueprintReadOnly) float Integrity = 1.f;		// 1 = neuve, 0 = ne protège plus rien
	UPROPERTY(BlueprintReadOnly) FName PieceId;				// la pièce d'où vient la couche (pour les journaux)
};

// --- Données du catalogue (pas besoin de réflexion Unreal : ce sont de simples tables C++) ---

// Ce qu'un matériau arrête. Les valeurs sont des dégâts retirés à chaque coup (réduction brute),
// multipliés par l'état de la couche (Integrity).
struct FABMaterialStats
{
	float Reduction[ABDamageTypeCount];	// par type de coup : taille, estoc, contondant
	float WearPerPoint;					// perte d'Integrity par point de dégât arrêté
	float GapChance;					// chance de base qu'un coup trouve un défaut et passe sous cette couche
};

struct FABWeaponStats
{
	FName Id;
	const TCHAR* Name;
	float Damage[ABDamageTypeCount];	// 0 = cette arme ne porte pas ce type de coup
	float GapSkill;						// facilité à trouver les défauts (dague, estoc)
	// Préférence de zone de cette arme (multiplie les poids de base). 1 = neutre.
	float ZoneBias[ABZoneCount];
};

struct FABArmorPiece
{
	FName Id;
	const TCHAR* Name;
	float Cost;
	EABArmorMaterial Material;
	uint8 ZoneMask;		// bits : 1 << EABBodyZone
	FName Slot;			// deux pièces du même emplacement ne se portent pas ensemble (chapel ou bassinet)
};

namespace ABEquipment
{
	const FABMaterialStats& GetMaterial(EABArmorMaterial Material);
	const FABWeaponStats* FindWeapon(FName Id);
	// Ce qu'on peut acheter : pièces d'armure et armes d'appoint.
	const FABArmorPiece* FindPiece(FName Id);
	const FABWeaponStats* FindSidearm(FName Id);
	float SidearmCost(FName Id);

	// Équipe un soldat : budget = moyenne de la troupe ± écart, achats dans l'ordre des priorités (un peu mélangé).
	// OutLayers : couches d'armure triées de l'intérieur vers l'extérieur. OutSidearm : arme d'appoint (NAME_None si aucune).
	// OutSummary : la liste des achats, pour le journal.
	void Outfit(const UABTroopData& Troop, FRandomStream& Rng, TArray<FABArmorLayer>& OutLayers, FName& OutSidearm, FString& OutSummary);

	// Protection totale d'une zone contre un type de coup (état des couches compris).
	float Protection(const TArray<FABArmorLayer>& Layers, EABBodyZone Zone, EABDamageType Type);

	const TCHAR* ZoneName(EABBodyZone Zone);
	const TCHAR* DamageTypeName(EABDamageType Type);
}
