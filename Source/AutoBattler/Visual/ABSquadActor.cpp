#include "Visual/ABSquadActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Data/ABTroopData.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Simulation/ABFormation.h"

AABSquadActor::AABSquadActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Soldiers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Soldiers"));
	Soldiers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Soldiers->SetCastShadow(true);
	RootComponent = Soldiers;
}

void AABSquadActor::Init(int32 InSquadId, int32 InTeam)
{
	SquadId = InSquadId;
	Team = InTeam;

	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* S = Battle ? Battle->FindSquad(SquadId) : nullptr;
	if (!S || !S->Troop)
	{
		return;
	}

	Soldiers->SetStaticMesh(S->Troop->SoldierMesh);

	// Couleur de camp : le matériau de base des formes du moteur a un paramètre « Color ».
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetVectorParameterValue(TEXT("Color"), Team == 0 ? TeamColor0 : TeamColor1);
		Soldiers->SetMaterial(0, Material);
	}

	// Décalage aléatoire fixe, déterministe par escouade.
	FRandomStream JitterRng(SquadId * 7919 + 17);
	Jitter.SetNum(S->Troop->Soldiers);
	for (FVector2D& J : Jitter)
	{
		J = FVector2D(JitterRng.FRandRange(-20.f, 20.f), JitterRng.FRandRange(-20.f, 20.f));
	}

	CurrentPositions.Reset();
	RebuildInstances(S->Alive);
}

void AABSquadActor::RebuildInstances(int32 Count)
{
	Soldiers->ClearInstances();
	CurrentPositions.SetNum(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		// Position calée au premier Tick.
		CurrentPositions[i] = GetActorLocation();
		Soldiers->AddInstance(FTransform(FRotator::ZeroRotator, CurrentPositions[i], FVector::OneVector), /*bWorldSpace*/ true);
	}
}

void AABSquadActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* S = Battle ? Battle->FindSquad(SquadId) : nullptr;
	if (!S || !S->Troop)
	{
		return;
	}

	if (!S->IsAlive())
	{
		SetActorHiddenInGame(true);
		return;
	}

	// Le nombre de soldats a changé (pertes) : on reconstruit, les soldats se recalent sur leur place.
	if (Soldiers->GetInstanceCount() != S->Alive)
	{
		RebuildInstances(S->Alive);
	}

	ABFormation::ComputeSlots(S->ActiveOrders.Formation, S->Alive, S->Troop->Files, S->Troop->Spacing, SlotsScratch);

	const float Z = GetActorLocation().Z;
	const FRotator Facing(0.f, S->Facing, 0.f);
	const FVector Scale = S->Troop->SoldierScale;
	// Les formes du moteur font 100 cm de haut, centrées : on les remonte de moitié.
	const float HalfHeight = 50.f * Scale.Z;
	const bool bSnap = (Soldiers->GetInstanceCount() > 0 && CurrentPositions.Num() > 0 && CurrentPositions[0] == GetActorLocation());

	for (int32 i = 0; i < SlotsScratch.Num(); ++i)
	{
		const FVector2D Local = SlotsScratch[i] + (Jitter.IsValidIndex(i) ? Jitter[i] : FVector2D::ZeroVector);
		const FVector Offset = Facing.RotateVector(FVector(Local.X, Local.Y, 0.f));
		const FVector Target(S->Position.X + Offset.X, S->Position.Y + Offset.Y, Z + HalfHeight);

		CurrentPositions[i] = bSnap ? Target : FMath::VInterpConstantTo(CurrentPositions[i], Target, DeltaSeconds, SoldierCatchUpSpeed);

		const bool bLast = (i == SlotsScratch.Num() - 1);
		Soldiers->UpdateInstanceTransform(i, FTransform(Facing, CurrentPositions[i], Scale),
			/*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ bLast, /*bTeleport*/ true);
	}

	SetActorLocation(FVector(S->Position, Z));
}
