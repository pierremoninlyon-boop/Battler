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

// D'où vient un coup, vu par celui qui le reçoit.
enum class EABSide : uint8
{
	Front,
	Flank,
	Rear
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
	UPROPERTY(BlueprintReadOnly) int32 StartAlive = 0;
	UPROPERTY(BlueprintReadOnly) float Morale = 0.f;
	UPROPERTY(BlueprintReadOnly) float Experience = 0.f;
	UPROPERTY(BlueprintReadOnly) EABSquadMode Mode = EABSquadMode::Deployed;
	UPROPERTY(BlueprintReadOnly) int32 TargetId = INDEX_NONE;

	// --- Officier ---
	UPROPERTY(BlueprintReadOnly) bool bHasOfficer = false;		// l'escouade a commencé avec un officier
	UPROPERTY(BlueprintReadOnly) bool bOfficerAlive = false;
	UPROPERTY(BlueprintReadOnly) bool bOfficerOverride = false;	// l'officier a changé la formation (hérisson)

	// --- Ce que l'affichage peut montrer ---
	UPROPERTY(BlueprintReadOnly) bool bDisobeying = false;		// suit ses ordres par défaut au lieu des tiens
	UPROPERTY(BlueprintReadOnly) bool bInMelee = false;
	UPROPERTY(BlueprintReadOnly) bool bCharging = false;
	UPROPERTY(BlueprintReadOnly) bool bDisengaging = false;		// cavalerie qui se dégage pour recharger
	UPROPERTY(BlueprintReadOnly) bool bHoldsToDeath = false;	// a choisi de se sacrifier plutôt que de céder
	UPROPERTY(BlueprintReadOnly) bool bLeftField = false;		// sortie du terrain en fuyant

	// --- Mémoire interne de la simulation (pas besoin de l'exposer) ---

	// Ordres de déplacement traduits en positions monde au déploiement.
	FVector2D Anchor = FVector2D::ZeroVector;			// « tenir position » : le point à tenir
	FVector2D AdvanceTarget = FVector2D::ZeroVector;	// « avancer vers X »
	bool bAdvanceTowardEnemy = false;					// X non précisé : vers l'ennemi
	int32 FollowSquadId = INDEX_NONE;					// « suivre »
	FVector2D FollowOffset = FVector2D::ZeroVector;		// place relative au chef suivi, dans son repère

	float DecisionTimer = 0.f;
	float ObedienceTimer = 0.f;
	float StateTimer = 0.f;			// temps passé dans le mode actuel
	float NotLosingTimer = 0.f;		// temps passé sans perdre l'échange (pour se ressaisir)
	float SafeTimer = 0.f;			// temps passé hors de danger
	float UnderFireTimer = 1000.f;	// temps depuis la dernière volée reçue
	float CurrentSpeed = 0.f;		// cm/s, pour l'impact des charges
	float MoraleAtContact = 0.f;	// moral au début de la mêlée (cavalerie)
	FVector2D DisengagePoint = FVector2D::ZeroVector;
	bool bSacrificeRolled = false;

	float ReloadTimer = 0.f;
	int32 AmmoLeft = 0;
	float PendingLosses = 0.f;		// fraction de soldat en attente
	float RecentLosses = 0.f;		// pertes récentes (s'efface en ~10 s), pour comparer qui perd l'échange

	TArray<int32> Contacts;			// escouades ennemies au contact, recalculées à chaque pas

	bool IsAlive() const { return Mode != EABSquadMode::Destroyed && Alive > 0; }
	bool IsStanding() const { return Mode == EABSquadMode::Steady || Mode == EABSquadMode::GivingGround; }
	float LossRatio() const { return StartAlive > 0 ? 1.f - static_cast<float>(Alive) / StartAlive : 0.f; }
	float RecentLossRate() const { return StartAlive > 0 ? RecentLosses / StartAlive : 0.f; }
};
