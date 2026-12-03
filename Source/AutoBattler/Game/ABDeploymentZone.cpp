#include "Game/ABDeploymentZone.h"
#include "Components/BoxComponent.h"

AABDeploymentZone::AABDeploymentZone()
{
	PrimaryActorTick.bCanEverTick = false;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2500.f, 6000.f, 50.f)); // 50 m de profondeur, 120 m de large
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->SetHiddenInGame(false);	// visible en jeu : les traits de la boîte
	Area->SetLineThickness(20.f);	// LineThickness est protégé depuis UE 5.8 : on passe par le setter
	RootComponent = Area;
}

void AABDeploymentZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateTeamColor();
}

void AABDeploymentZone::UpdateTeamColor()
{
	Area->ShapeColor = (Team == 0) ? FColor(40, 90, 255) : FColor(255, 50, 50);
	Area->MarkRenderStateDirty();
}

bool AABDeploymentZone::ContainsPoint(const FVector2D& WorldPoint) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(FVector(WorldPoint, GetActorLocation().Z));
	const FVector Extent = Area->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y;
}

bool AABDeploymentZone::ContainsFootprint(const FVector2D& Center, const FVector2D& HalfSize, float YawDeg) const
{
	const FRotator Rot(0.f, YawDeg, 0.f);
	const FVector2D Corners[4] = {
		FVector2D( HalfSize.X,  HalfSize.Y), FVector2D( HalfSize.X, -HalfSize.Y),
		FVector2D(-HalfSize.X,  HalfSize.Y), FVector2D(-HalfSize.X, -HalfSize.Y)
	};
	for (const FVector2D& C : Corners)
	{
		const FVector Rotated = Rot.RotateVector(FVector(C.X, C.Y, 0.f));
		if (!ContainsPoint(Center + FVector2D(Rotated.X, Rotated.Y)))
		{
			return false;
		}
	}
	return true;
}
