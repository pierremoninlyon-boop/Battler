#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "ABCameraPawn.generated.h"

class USceneComponent;
class USpringArmComponent;
class UCameraComponent;

// Caméra isométrique : projection orthographique, vue de biais à 45°,
// déplacement au clavier, zoom à la molette, rotation par quarts de tour.
UCLASS()
class AUTOBATTLER_API AABCameraPawn : public APawn
{
	GENERATED_BODY()

public:
	AABCameraPawn();

	virtual void Tick(float DeltaSeconds) override;

	void AddPanInput(const FVector2D& Input);	// X = avant, Y = droite, dans le repère de l'écran
	void AddZoomInput(float Steps);				// molette
	void RotateQuarter(int32 Direction);		// +1 / -1

	// Glisser au clic molette : on « attrape » le sol, il suit la souris.
	// PixelDelta = déplacement de la souris en pixels (Y positif = vers le haut),
	// ViewportWidth = largeur de la fenêtre en pixels.
	void AddDragInput(const FVector2D& PixelDelta, float ViewportWidth);
	// Glisser au clic droit : la caméra tourne autour du point visé (souris vers la droite = vue qui tourne à droite).
	void AddRotateDragInput(float PixelDeltaX);

	// Vitesse du glisser au clic molette (1 = le sol suit exactement la souris).
	UPROPERTY(EditAnywhere, Category = "Caméra") float DragSpeed = 2.5f;
	// Rotation au clic droit glissé : degrés par pixel.
	UPROPERTY(EditAnywhere, Category = "Caméra") float RotateDragSpeed = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Caméra") float PanSpeed = 3000.f;		// cm/s à zoom moyen
	UPROPERTY(EditAnywhere, Category = "Caméra") float MinOrthoWidth = 800.f;
	UPROPERTY(EditAnywhere, Category = "Caméra") float MaxOrthoWidth = 25000.f;
	UPROPERTY(EditAnywhere, Category = "Caméra") float ZoomStep = 0.15f;		// 15 % par cran
	UPROPERTY(EditAnywhere, Category = "Caméra") float Pitch = -60.f;		// vue plongeante (−35 = isométrique classique, −90 = vue de dessus)

	// Inverse le sens du déplacement au clavier (avant/arrière, gauche/droite).
	UPROPERTY(EditAnywhere, Category = "Caméra") bool bInvertPanForward = false;
	UPROPERTY(EditAnywhere, Category = "Caméra") bool bInvertPanRight = false;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Arm;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;

private:
	FVector2D PendingPan = FVector2D::ZeroVector;
	float TargetYaw = 45.f;
	float TargetOrthoWidth = 4500.f;
};
