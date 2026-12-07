#pragma once

#include "CoreMinimal.h"
#include "ABProjectile.generated.h"

// Un projectile réel (une flèche pour l'instant) : il vole, retombe sous son poids,
// ralentit dans l'air, et touche le premier soldat ou bouclier qu'il rencontre, ami compris.
// Il ne s'arrête qu'une fois planté (dans le sol, un bouclier ou un soldat).
USTRUCT(BlueprintType)
struct FABProjectile
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FVector Position = FVector::ZeroVector;		// cm, Z = hauteur au-dessus du sol
	UPROPERTY(BlueprintReadOnly) FVector PrevPosition = FVector::ZeroVector;	// au pas précédent, pour lisser l'affichage
	UPROPERTY(BlueprintReadOnly) FVector Velocity = FVector::ZeroVector;		// cm/s
	UPROPERTY(BlueprintReadOnly) float Mass = 0.07f;							// kg
	UPROPERTY(BlueprintReadOnly) int32 ShooterId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 ShooterSquadId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 Team = 0;
	UPROPERTY(BlueprintReadOnly) bool bFlying = true;
	// Planté dans un soldat : il le suit (et disparaît avec lui de l'affichage s'il quitte le terrain).
	UPROPERTY(BlueprintReadOnly) int32 StuckInId = INDEX_NONE;

	FVector2D Origin = FVector2D::ZeroVector;	// d'où il est parti (pour savoir si la victime l'a vu venir)
	FVector2D AimPoint = FVector2D::ZeroVector;	// où le tireur visait (pour que sa troupe corrige le tir suivant)
	bool bHasAim = false;
	FVector StuckOffset = FVector::ZeroVector;	// position relative au soldat où il est planté
	float Age = 0.f;							// secondes depuis le tir
	float PlantedTime = 0.f;					// secondes depuis qu'il est planté
};
