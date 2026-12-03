#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ABDeploymentZone.generated.h"

class UBoxComponent;

// Zone où un camp peut poser ses troupes. Son axe +X doit pointer vers l'ennemi.
UCLASS()
class AUTOBATTLER_API AABDeploymentZone : public AActor
{
	GENERATED_BODY()

public:
	AABDeploymentZone();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Déploiement") int32 Team = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UBoxComponent> Area;

	// Vrai si un point du sol est dans la zone.
	bool ContainsPoint(const FVector2D& WorldPoint) const;

	// Vrai si un rectangle d'escouade (centre, demi-taille, orientation en degrés) tient entièrement dans la zone.
	bool ContainsFootprint(const FVector2D& Center, const FVector2D& HalfSize, float YawDeg) const;

	// Met la couleur du cadre selon le camp (bleu = joueur, rouge = ennemi).
	void UpdateTeamColor();

	virtual void OnConstruction(const FTransform& Transform) override;
};
