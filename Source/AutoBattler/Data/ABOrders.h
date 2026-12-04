#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ABOrders.generated.h"

// Catégorie « Déplacement ». Premier jalon : HoldPosition, AdvanceTo, Follow.
UENUM(BlueprintType)
enum class EABMovement : uint8
{
	HoldPosition	UMETA(DisplayName = "Tenir position"),
	AdvanceTo		UMETA(DisplayName = "Avancer vers X"),
	Follow			UMETA(DisplayName = "Suivre"),
	Patrol			UMETA(DisplayName = "Patrouiller (plus tard)"),
	Scout			UMETA(DisplayName = "Explorer (plus tard)")
};

// Catégorie « Agressivité », de la plus agressive à la plus prudente.
UENUM(BlueprintType)
enum class EABAggression : uint8
{
	AttackOnSight				UMETA(DisplayName = "Attaque à vue"),
	AvoidExceptTargets			UMETA(DisplayName = "Évite le conflit sauf contre X"),
	AvoidExceptTargetsAvoidY	UMETA(DisplayName = "Évite le conflit sauf contre X, en évitant Y"),
	AvoidConflict				UMETA(DisplayName = "Évite le conflit")
};

// Catégorie « Formation ». Premier jalon : Line, Column, Hedgehog.
UENUM(BlueprintType)
enum class EABFormation : uint8
{
	Line		UMETA(DisplayName = "Ligne"),
	Column		UMETA(DisplayName = "Colonne"),
	Hedgehog	UMETA(DisplayName = "Hérisson"),
	Wedge		UMETA(DisplayName = "Coin (plus tard)"),
	Loose		UMETA(DisplayName = "Ordre lâche (plus tard)")
};

// Distances de contournement des « Y », communes à toutes les troupes.
// Les valeurs en mètres seront réglées dans un Data Asset de réglages (étape 3).
// Chaque type de troupe a sa valeur par défaut dans DefaultOrders, modifiable par escouade.
UENUM(BlueprintType)
enum class EABAvoidDistance : uint8
{
	OutOfCharge	UMETA(DisplayName = "Hors de portée de charge (~30 m)"),
	OutOfRange	UMETA(DisplayName = "Hors de portée de tir (~250 m)"),
	OutOfSight	UMETA(DisplayName = "Hors de vue")
};

// Les ordres d'une escouade : une valeur par catégorie.
USTRUCT(BlueprintType)
struct FABOrders
{
	GENERATED_BODY()

	// --- Déplacement ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Déplacement")
	EABMovement Movement = EABMovement::HoldPosition;

	// Destination de « Avancer vers X », relative à la zone de déploiement (cm). Zéro = vers l'ennemi.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Déplacement")
	FVector2D Location = FVector2D::ZeroVector;

	// Index (dans le preset) de l'escouade à suivre.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Déplacement")
	int32 FollowSquadIndex = INDEX_NONE;

	// --- Agressivité ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Agressivité")
	EABAggression Aggression = EABAggression::AttackOnSight;

	// Les « X » : types de troupes qu'on accepte d'attaquer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Agressivité")
	FGameplayTagContainer AggressionTargets;

	// Les « Y » : types de troupes à contourner.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Agressivité")
	FGameplayTagContainer AvoidTargets;

	// À quelle distance contourner les « Y ».
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Agressivité")
	EABAvoidDistance AvoidDistance = EABAvoidDistance::OutOfCharge;

	// --- Formation ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Formation")
	EABFormation Formation = EABFormation::Line;

	bool operator==(const FABOrders& Other) const
	{
		return Movement == Other.Movement && Location == Other.Location && FollowSquadIndex == Other.FollowSquadIndex
			&& Aggression == Other.Aggression && AggressionTargets == Other.AggressionTargets
			&& AvoidTargets == Other.AvoidTargets && AvoidDistance == Other.AvoidDistance && Formation == Other.Formation;
	}
	bool operator!=(const FABOrders& Other) const { return !(*this == Other); }
};
