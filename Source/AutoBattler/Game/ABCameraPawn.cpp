#include "Game/ABCameraPawn.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/SceneComponent.h"

AABCameraPawn::AABCameraPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(Root);
	Arm->TargetArmLength = 20000.f;		// loin : en orthographique, la distance ne change pas la taille
	Arm->bDoCollisionTest = false;		// sinon le bras se raccourcit contre le décor
	Arm->bEnableCameraLag = false;
	Arm->SetRelativeRotation(FRotator(Pitch, TargetYaw, 0.f));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
	Camera->SetProjectionMode(ECameraProjectionMode::Orthographic);
	Camera->SetOrthoWidth(TargetOrthoWidth);
}

void AABCameraPawn::AddPanInput(const FVector2D& Input)
{
	PendingPan += Input;
}

void AABCameraPawn::AddZoomInput(float Steps)
{
	TargetOrthoWidth = FMath::Clamp(TargetOrthoWidth * FMath::Pow(1.f - ZoomStep, Steps), MinOrthoWidth, MaxOrthoWidth);
}

void AABCameraPawn::RotateQuarter(int32 Direction)
{
	TargetYaw += 90.f * FMath::Sign(Direction);
}

void AABCameraPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Rotation douce vers le quart de tour visé.
	FRotator R = Arm->GetRelativeRotation();
	R.Yaw = FMath::FInterpTo(R.Yaw, TargetYaw, DeltaSeconds, 8.f);
	R.Pitch = Pitch;
	Arm->SetRelativeRotation(R);

	// Zoom doux.
	Camera->SetOrthoWidth(FMath::FInterpTo(Camera->OrthoWidth, TargetOrthoWidth, DeltaSeconds, 10.f));

	// Déplacement dans le repère de la caméra, plus rapide quand on est dézoomé.
	if (!PendingPan.IsNearlyZero())
	{
		const FRotator YawOnly(0.f, R.Yaw, 0.f);
		const FVector Forward = YawOnly.RotateVector(FVector::ForwardVector);
		const FVector Right = YawOnly.RotateVector(FVector::RightVector);
		const float ZoomFactor = Camera->OrthoWidth / 9000.f;
		const FVector2D Pan = PendingPan.GetClampedToMaxSize(1.f);
		AddActorWorldOffset((Forward * Pan.X + Right * Pan.Y) * PanSpeed * ZoomFactor * DeltaSeconds);
	}
	PendingPan = FVector2D::ZeroVector;
}
