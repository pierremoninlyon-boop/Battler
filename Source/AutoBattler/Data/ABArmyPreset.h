#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Data/ABOrders.h"
#include "ABArmyPreset.generated.h"

class UABTroopData;

// Une escouade à poser au début de la bataille.
USTRUCT(BlueprintType)
struct FABSquadSpawn
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) TObjectPtr<UABTroopData> Troop;

	// Position relative à la zone de déploiement, en cm. +X = vers l'ennemi.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector2D Position = FVector2D::ZeroVector;

	// Orientation relative à la zone, en degrés. 0 = face à l'ennemi.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Facing = 0.f;

	// L'escouade a un officier : meilleure obéissance, et il adapte le comportement seul
	// (premier jalon : le lancier passe en hérisson face à la cavalerie). Il peut être tué.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasOfficer = false;

	// Faux = utiliser les ordres ci-dessous au lieu de ceux du type de troupe.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bUseDefaultOrders = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "!bUseDefaultOrders"))
	FABOrders Orders;
};

// Une armée complète, réglée dans l'éditeur (premier jalon : pas de menus).
UCLASS(BlueprintType)
class AUTOBATTLER_API UABArmyPreset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FABSquadSpawn> Squads;
};
