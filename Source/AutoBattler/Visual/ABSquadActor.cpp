#include "Visual/ABSquadActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "DrawDebugHelpers.h"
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

	// L'officier : un cylindre plus grand, doré, devant le bloc.
	Officer = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Officer"));
	Officer->SetupAttachment(Soldiers);
	Officer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Officer->SetUsingAbsoluteLocation(true);
	Officer->SetUsingAbsoluteRotation(true);
	Officer->SetVisibility(false);

	// L'étiquette : type, état et moral, toujours tournée vers la caméra.
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Soldiers);
	Label->SetUsingAbsoluteRotation(true);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 600.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(220.f);
}

void AABSquadActor::Init(int32 InSquadId, int32 InTeam)
{
	SquadId = InSquadId;
	Team = InTeam;

	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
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

		OfficerMaterial = UMaterialInstanceDynamic::Create(Base, this);
		OfficerMaterial->SetVectorParameterValue(TEXT("Color"), OfficerColor);
		Officer->SetMaterial(0, OfficerMaterial);
	}

	Officer->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	Officer->SetWorldScale3D(FVector(0.6f, 0.6f, 2.3f));
	Officer->SetVisibility(S->bOfficerAlive);

	Label->SetTextRenderColor((Team == 0 ? TeamColor0 : TeamColor1).ToFColor(true));
	Label->SetVisibility(bShowLabel);

	// Décalage aléatoire fixe, déterministe par escouade.
	FRandomStream JitterRng(SquadId * 7919 + 17);
	Jitter.SetNum(S->Troop->Soldiers);
	for (FVector2D& J : Jitter)
	{
		J = FVector2D(JitterRng.FRandRange(-20.f, 20.f), JitterRng.FRandRange(-20.f, 20.f));
	}

	// Les volées de flèches : la simulation prévient, l'acteur du tireur les dessine.
	VolleyHandle = Battle->OnVolley.AddUObject(this, &AABSquadActor::OnVolley);

	CurrentPositions.Reset();
	RebuildInstances(S->Alive);
	UpdateLabel(*S);
}

void AABSquadActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UABBattleSubsystem* Battle = World->GetSubsystem<UABBattleSubsystem>())
		{
			Battle->OnVolley.Remove(VolleyHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AABSquadActor::RebuildInstances(int32 Count)
{
	// On garde la position affichée des survivants : seuls les derniers disparaissent.
	const TArray<FVector> Old = CurrentPositions;
	Soldiers->ClearInstances();
	CurrentPositions.SetNum(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		CurrentPositions[i] = Old.IsValidIndex(i) ? Old[i] : GetActorLocation();
		Soldiers->AddInstance(FTransform(FRotator::ZeroRotator, CurrentPositions[i], FVector::OneVector), /*bWorldSpace*/ true);
	}
}

void AABSquadActor::OnVolley(int32 ShooterId, int32 TargetId)
{
	if (ShooterId != SquadId)
	{
		return;
	}
	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* Shooter = Battle ? Battle->FindSquad(ShooterId) : nullptr;
	const FABSquadState* Target = Battle ? Battle->FindSquad(TargetId) : nullptr;
	if (!Shooter || !Target)
	{
		return;
	}

	// Quelques flèches en cloche, dessinées en lignes de débogage (en attendant des particules).
	const float Z = GetActorLocation().Z + 150.f;
	const FVector From(Shooter->Position, Z);
	const FVector To(Target->Position, Z);
	const float Height = FVector::Dist(From, To) * 0.25f;
	const FVector Side = FVector::CrossProduct((To - From).GetSafeNormal(), FVector::UpVector) * 300.f;
	const FColor Color = Team == 0 ? FColor(120, 160, 255) : FColor(255, 140, 120);
	for (int32 Arrow = -1; Arrow <= 1; ++Arrow)
	{
		FVector Prev = From + Side * Arrow;
		constexpr int32 Segments = 8;
		for (int32 k = 1; k <= Segments; ++k)
		{
			const float T = static_cast<float>(k) / Segments;
			const FVector P = FMath::Lerp(From, To, T) + Side * Arrow + FVector(0.f, 0.f, 4.f * Height * T * (1.f - T));
			DrawDebugLine(GetWorld(), Prev, P, Color, false, 0.6f, 0, 8.f);
			Prev = P;
		}
	}
}

void AABSquadActor::UpdateLabel(const FABSquadState& S)
{
	if (!bShowLabel)
	{
		return;
	}

	FString State;
	switch (S.Mode)
	{
	case EABSquadMode::Deployed:     State = TEXT("Prête"); break;
	case EABSquadMode::Steady:       State = S.bInMelee ? TEXT("Mêlée") : TEXT("Ferme"); break;
	case EABSquadMode::GivingGround: State = TEXT("Cède du terrain"); break;
	case EABSquadMode::Fleeing:      State = TEXT("FUIT"); break;
	case EABSquadMode::Destroyed:    State = TEXT("Détruite"); break;
	}
	if (S.bCharging)        { State += TEXT(" · Charge !"); }
	if (S.bDisengaging)     { State += TEXT(" · Se dégage"); }
	if (S.bOfficerOverride) { State += TEXT(" · Hérisson"); }
	if (S.bHoldsToDeath)    { State += TEXT(" · Tient jusqu'au bout"); }
	if (S.bDisobeying)      { State += TEXT(" · Désobéit"); }
	if (S.bHasOfficer && !S.bOfficerAlive) { State += TEXT(" · Officier tombé"); }

	const FString Text = FString::Printf(TEXT("%s (%d)\n%s · moral %d"),
		*S.Troop->DisplayName.ToString(), S.Alive, *State, FMath::RoundToInt(S.Morale));
	Label->SetText(FText::FromString(Text));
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

	// En fuite : couleur ternie. On ne change le matériau que quand l'état change.
	if (S->Mode != ShownMode && Material)
	{
		const FLinearColor Base = Team == 0 ? TeamColor0 : TeamColor1;
		const bool bFleeing = S->Mode == EABSquadMode::Fleeing;
		Material->SetVectorParameterValue(TEXT("Color"), bFleeing ? FMath::Lerp(Base, FLinearColor(0.3f, 0.3f, 0.3f), 0.7f) : Base);
		ShownMode = S->Mode;
	}

	// Le nombre de soldats a changé (pertes) : on retire les derniers.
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
	// En fuite, le bloc se défait : les soldats s'éparpillent.
	const bool bBroken = S->Mode == EABSquadMode::Fleeing;
	const float SlotSpread = bBroken ? 1.6f : 1.f;
	const float JitterSpread = bBroken ? 5.f : 1.f;
	const float CatchUp = bBroken ? SoldierCatchUpSpeed * 2.f : SoldierCatchUpSpeed;

	for (int32 i = 0; i < SlotsScratch.Num(); ++i)
	{
		const FVector2D Local = SlotsScratch[i] * SlotSpread + (Jitter.IsValidIndex(i) ? Jitter[i] * JitterSpread : FVector2D::ZeroVector);
		const FVector Offset = Facing.RotateVector(FVector(Local.X, Local.Y, 0.f));
		const FVector Target(S->Position.X + Offset.X, S->Position.Y + Offset.Y, Z + HalfHeight);

		CurrentPositions[i] = bSnap ? Target : FMath::VInterpConstantTo(CurrentPositions[i], Target, DeltaSeconds, CatchUp);

		const bool bLast = (i == SlotsScratch.Num() - 1);
		Soldiers->UpdateInstanceTransform(i, FTransform(Facing, CurrentPositions[i], Scale),
			/*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ bLast, /*bTeleport*/ true);
	}

	SetActorLocation(FVector(S->Position, Z));

	// L'officier, devant le centre du bloc.
	Officer->SetVisibility(S->bOfficerAlive);
	if (S->bOfficerAlive)
	{
		const FVector2D Half = ABFormation::HalfExtent(S->ActiveOrders.Formation, FMath::Max(S->Alive, 1), S->Troop->Files, S->Troop->Spacing);
		const FVector Front = Facing.RotateVector(FVector(Half.X * SlotSpread + 150.f, 0.f, 0.f));
		Officer->SetWorldLocationAndRotation(FVector(S->Position.X + Front.X, S->Position.Y + Front.Y, Z + 115.f), Facing);
	}

	// L'étiquette, tournée vers la caméra.
	if (bShowLabel)
	{
		UpdateLabel(*S);
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				const FVector ToCamera = -PC->PlayerCameraManager->GetCameraRotation().Vector();
				Label->SetWorldRotation(ToCamera.Rotation());
			}
		}
	}
}
