#pragma once

#include "CoreMinimal.h"
#include "Data/ABOrders.h"
#include "ABSquadState.generated.h"

class UABTroopData;

UENUM(BlueprintType)
enum class EABSquadMode : uint8
{
	Deployed,		// posée, la bataille n'a pas commencé
	Steady,			// ferme : suit ses ordres ou son instinct
	GivingGround,	// cède du terrain : recule en ordre en se battant
	Fleeing,		// fuit en désordre
	Destroyed		// anéantie ou sortie du terrain
};

// L'état logique d'une escouade. La simulation ne manipule que ça ;
// les acteurs visuels se contentent de le lire.
USTRUCT(BlueprintType)
struct FABSquadState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 Id = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 Team = 0;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<const UABTroopData> Troop;

	UPROPERTY(BlueprintReadOnly) FABOrders GivenOrders;		// ce que le joueur a donné
	UPROPERTY(BlueprintReadOnly) FABOrders ActiveOrders;	// ce que l'escouade fait vraiment (obéissance)

	UPROPERTY(BlueprintReadOnly) FVector2D Position = FVector2D::ZeroVector;	// centre du bloc, cm
	UPROPERTY(BlueprintReadOnly) float Facing = 0.f;							// degrés, 0 = +X monde
	UPROPERTY(BlueprintReadOnly) int32 Alive = 0;
	UPROPERTY(BlueprintReadOnly) float Morale = 0.f;
	UPROPERTY(BlueprintReadOnly) float Experience = 0.f;
	UPROPERTY(BlueprintReadOnly) EABSquadMode Mode = EABSquadMode::Deployed;
	UPROPERTY(BlueprintReadOnly) int32 TargetId = INDEX_NONE;

	float ReloadTimer = 0.f;
	int32 AmmoLeft = 0;
	float PendingLosses = 0.f;	// fraction de soldat en attente

	bool IsAlive() const { return Mode != EABSquadMode::Destroyed && Alive > 0; }
};
