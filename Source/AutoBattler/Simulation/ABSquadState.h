#pragma once

#include "CoreMinimal.h"
#include "Data/ABOrders.h"
#include "ABSquadState.generated.h"

class UABTroopData;

// L'ordre que l'officier crie à ses soldats. Seuls ceux qui l'entendent
// et sont encore assez calmes pour réagir l'appliquent.
UENUM(BlueprintType)
enum class EABShout : uint8
{
	None		UMETA(DisplayName = "Aucun"),
	Advance		UMETA(DisplayName = "En avant"),
	Hold		UMETA(DisplayName = "Tenez"),
	FaceThreat	UMETA(DisplayName = "Faites face"),
	Tighten		UMETA(DisplayName = "Serrez les rangs"),
	FallBack	UMETA(DisplayName = "Reculez"),
	Shoot		UMETA(DisplayName = "Tirez"),
	Shields		UMETA(DisplayName = "Boucliers"),
	Charge		UMETA(DisplayName = "Chargez"),
	SpearLine	UMETA(DisplayName = "Piques en ligne"),	// lanciers : en ligne, toutes les lances couchées dans la même direction
	SpearSquare	UMETA(DisplayName = "Formez le carré")	// lanciers : en carré, lances couchées vers l'extérieur de chaque côté
};

// Une troupe : un groupe de soldats liés lâchement (ils restent près de leurs camarades,
// sans place fixe). Elle ne prend aucune décision elle-même : ce sont ses soldats
// et son officier qui décident.
USTRUCT(BlueprintType)
struct FABSquadState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 Id = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 Team = 0;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<const UABTroopData> Troop;

	// Gardés pour plus tard : les ordres ne sont pas utilisés dans ce premier test.
	UPROPERTY(BlueprintReadOnly) FABOrders GivenOrders;

	UPROPERTY(BlueprintReadOnly) TArray<int32> Members;		// Id des soldats
	UPROPERTY(BlueprintReadOnly) int32 OfficerId = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly) FVector2D Home = FVector2D::ZeroVector;		// point de déploiement
	UPROPERTY(BlueprintReadOnly) float HomeFacing = 0.f;
	UPROPERTY(BlueprintReadOnly) FVector2D Centroid = FVector2D::ZeroVector;	// centre des combattants encore en rang

	// Dernier ordre de l'officier.
	UPROPERTY(BlueprintReadOnly) EABShout Shout = EABShout::None;
	FVector2D ShoutDir = FVector2D::ZeroVector;		// direction (faire face, reculer)
	FVector2D ShoutPoint = FVector2D::ZeroVector;	// où reculer
	int32 ShoutTargetId = INDEX_NONE;				// cible désignée (tir)
	float ShoutTimer = 0.f;
	float ShoutPace = 1.f;		// secondes entre deux ordres : courte au contact, longue loin de l'ennemi
	float ShoutAge = 0.f;		// depuis combien de temps l'ordre actuel est donné

	// Lanciers déployés près d'archers : la troupe qu'ils protègent, et d'où vient la menace.
	int32 GuardedSquadId = INDEX_NONE;
	FVector2D ThreatDir = FVector2D::ZeroVector;

	// État neutre (loin du combat, voir NeutralRadius) : la troupe marche en bloc vers NeutralGoal,
	// que son officier revoit toutes les NeutralThinkInterval secondes.
	UPROPERTY(BlueprintReadOnly) bool bNeutral = false;
	FVector2D NeutralGoal = FVector2D::ZeroVector;
	float NeutralTimer = 0.f;

	// Commandement : l'objectif que l'officier a choisi, la zone de tir qu'il a désignée aux archers, et l'état sans officier.
	FVector2D Objective = FVector2D::ZeroVector;
	bool bHasObjective = false;
	float ObjectiveTimer = 0.f;
	FVector2D ZoneCenter = FVector2D::ZeroVector;
	float ZoneUntil = -1.f;			// la zone vaut jusqu'à cet instant de bataille
	float ReplaceTimer = -1.f;		// >= 0 : officier tombé, remplaçant dans X secondes (la troupe est confuse)
	FVector2D SafePoint = FVector2D::ZeroVector;	// où elle se regroupe en attendant
	// Tir : la troupe corrige ses tirs d'après l'endroit où retombent ses flèches (portée et direction), et mesure sa réussite.
	float RangeBias = 0.f;	// cm ajoutés à la distance visée
	float YawBias = 0.f;	// degrés ajoutés à la direction
	float HitRate = 0.6f;	// part des dernières flèches tombées près de la cible visée (moyenne glissante)
	float SafeTimer = 0.f;

	// Comptes, mis à jour à chaque pas.
	UPROPERTY(BlueprintReadOnly) int32 StartCount = 0;
	UPROPERTY(BlueprintReadOnly) int32 InRanks = 0;		// vivants, ni en fuite ni sortis
	UPROPERTY(BlueprintReadOnly) int32 FightersInRanks = 0;	// dont combattants (hors officier)
	UPROPERTY(BlueprintReadOnly) int32 Fleeing = 0;
	UPROPERTY(BlueprintReadOnly) int32 Dead = 0;			// tombés : morts ou hors de combat
	UPROPERTY(BlueprintReadOnly) float AverageExhaustion = 0.f;	// sur 100, de ceux qui sont dans les rangs

	// Cohésion : le cadre de la troupe (centre = son officier, direction = vers l'ennemi), sa forme selon les ordres,
	// la taille de son enveloppe souple et la part des combattants qui y sont (ou près du bord).
	FVector2D FrameCenter = FVector2D::ZeroVector;
	FVector2D FrameDir = FVector2D(1.f, 0.f);
	EABFormation Shape = EABFormation::Line;
	FVector2D EnvHalf = FVector2D::ZeroVector;	// taille de l'enveloppe : rectangle (demi-profondeur, demi-largeur) ou coin (hauteur, base)
	UPROPERTY(BlueprintReadOnly) float Cohesion = 1.f;
};
