#include "Visual/ABSquadActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "DrawDebugHelpers.h"
#include "Data/ABTroopData.h"
#include "Data/ABBehaviorTuning.h"
#include "Simulation/ABBattleSubsystem.h"

namespace
{
	UInstancedStaticMeshComponent* MakeIsm(AActor* Owner, const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* Comp = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(true);
		return Comp;
	}
}

AABSquadActor::AABSquadActor()
{
	PrimaryActorTick.bCanEverTick = true;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// Un composant par apparence : les soldats y sont tous dessinés en un seul appel de rendu.
	Fighters = MakeIsm(this, TEXT("Fighters"));
	Officers = MakeIsm(this, TEXT("Officers"));
	Standards = MakeIsm(this, TEXT("Standards"));
	Fleeing = MakeIsm(this, TEXT("Fleeing"));
	Dead = MakeIsm(this, TEXT("Dead"));
	for (UInstancedStaticMeshComponent* Comp : { Fighters.Get(), Officers.Get(), Standards.Get(), Fleeing.Get(), Dead.Get() })
	{
		Comp->SetupAttachment(RootComponent);
		Comp->SetUsingAbsoluteLocation(true);
		Comp->SetUsingAbsoluteRotation(true);
	}

	// L'étiquette : type, effectif, moral, ordre de l'officier. Toujours tournée vers la caméra.
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetUsingAbsoluteRotation(true);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 500.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(160.f);
}

UMaterialInstanceDynamic* AABSquadActor::MakeMaterial(const FLinearColor& Color)
{
	// Le matériau de base des formes du moteur a un paramètre « Color ».
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Base, this);
	Mat->SetVectorParameterValue(TEXT("Color"), Color);
	return Mat;
}

void AABSquadActor::SetupInstances(UInstancedStaticMeshComponent* Comp, UStaticMesh* Mesh, const FLinearColor& Color)
{
	Comp->SetStaticMesh(Mesh);
	if (UMaterialInstanceDynamic* Mat = MakeMaterial(Color))
	{
		Comp->SetMaterial(0, Mat);
	}
}

void AABSquadActor::Init(int32 InSquadId, int32 InTeam)
{
	SquadId = InSquadId;
	Team = InTeam;

	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* Squad = Battle ? Battle->FindSquad(SquadId) : nullptr;
	if (!Squad || !Squad->Troop)
	{
		return;
	}

	const FLinearColor TeamColor = Team == 0 ? TeamColor0 : TeamColor1;
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));

	SetupInstances(Fighters, Squad->Troop->SoldierMesh, TeamColor);
	SetupInstances(Officers, Cylinder, OfficerColor);
	SetupInstances(Standards, Cube, StandardColor);
	SetupInstances(Fleeing, Squad->Troop->SoldierMesh, FMath::Lerp(TeamColor, FLinearColor(0.35f, 0.35f, 0.35f), 0.7f));
	SetupInstances(Dead, Squad->Troop->SoldierMesh, DeadColor);

	Label->SetTextRenderColor(TeamColor.ToFColor(true));
	Label->SetVisibility(bShowLabel);

	// Les flèches : la simulation prévient, l'acteur de la troupe du tireur les dessine.
	ArrowHandle = Battle->OnArrow.AddUObject(this, &AABSquadActor::OnArrow);
}

void AABSquadActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UABBattleSubsystem* Battle = World->GetSubsystem<UABBattleSubsystem>())
		{
			Battle->OnArrow.Remove(ArrowHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AABSquadActor::OnArrow(int32 ShooterId, int32 TargetId, bool bHit)
{
	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSoldier* Shooter = Battle ? Battle->FindSoldier(ShooterId) : nullptr;
	const FABSoldier* Target = Battle ? Battle->FindSoldier(TargetId) : nullptr;
	if (!Shooter || !Target || Shooter->SquadId != SquadId)
	{
		return;
	}

	// Une flèche en cloche, dessinée en lignes de débogage (en attendant des particules).
	const float Z = GetActorLocation().Z + 150.f;
	const FVector From(Shooter->Position, Z);
	const FVector To(Target->Position, Z - 100.f);
	const float Height = FVector::Dist(From, To) * 0.25f;
	const FColor Color = bHit ? FColor(255, 230, 120) : (Team == 0 ? FColor(120, 160, 255) : FColor(255, 140, 120));
	FVector Prev = From;
	constexpr int32 Segments = 8;
	for (int32 k = 1; k <= Segments; ++k)
	{
		const float T = static_cast<float>(k) / Segments;
		const FVector P = FMath::Lerp(From, To, T) + FVector(0.f, 0.f, 4.f * Height * T * (1.f - T));
		DrawDebugLine(GetWorld(), Prev, P, Color, false, 0.5f, 0, 4.f);
		Prev = P;
	}
}

void AABSquadActor::DrawVision(const FABSoldier& S, const FVector& At) const
{
	// Le cône de vision : net jusqu'à la portée dans le focus, puis la portée baisse vers le dos.
	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	float Range, Focus, Periphery;
	Battle->GetVision(S, Range, Focus, Periphery);
	const float EdgeRange = Battle->GetTuning() ? Battle->GetTuning()->PeripheryEdgeRange : 0.1f;

	const FColor Color = S.Place == EABPlace::Officer ? FColor(255, 210, 60) : (Team == 0 ? FColor(120, 160, 255) : FColor(255, 140, 120));
	const FVector Base = At + FVector(0.f, 0.f, 20.f);
	constexpr int32 Steps = 16;
	FVector Prev = Base;
	for (int32 k = 0; k <= Steps; ++k)
	{
		const float Angle = -Periphery + 2.f * Periphery * k / Steps;
		const float Abs = FMath::Abs(Angle);
		const float R = Abs <= Focus ? Range : Range * FMath::Lerp(1.f, EdgeRange, (Abs - Focus) / FMath::Max(Periphery - Focus, 1.f));
		const float Yaw = FMath::DegreesToRadians(S.Facing + Angle);
		const FVector P = Base + FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * R;
		DrawDebugLine(GetWorld(), Prev, P, Color, false, -1.f, 0, S.Place == EABPlace::Officer ? 6.f : 2.f);
		Prev = P;
	}
	DrawDebugLine(GetWorld(), Prev, Base, Color, false, -1.f, 0, S.Place == EABPlace::Officer ? 6.f : 2.f);
}

void AABSquadActor::UpdateLabel()
{
	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* Squad = Battle ? Battle->FindSquad(SquadId) : nullptr;
	if (!Squad || !bShowLabel)
	{
		return;
	}

	FString Shout;
	if (Battle->FindSoldier(Squad->OfficerId) && Battle->FindSoldier(Squad->OfficerId)->IsActive())
	{
		switch (Squad->Shout)
		{
		case EABShout::Advance:    Shout = TEXT("« En avant ! »"); break;
		case EABShout::Hold:       Shout = TEXT("« Tenez ! »"); break;
		case EABShout::FaceThreat: Shout = TEXT("« Faites face ! »"); break;
		case EABShout::Tighten:    Shout = TEXT("« Serrez les rangs ! »"); break;
		case EABShout::FallBack:   Shout = TEXT("« Reculez ! »"); break;
		case EABShout::Shoot:      Shout = TEXT("« Tirez ! »"); break;
		default: break;
		}
	}
	else if (Squad->OfficerId != INDEX_NONE)
	{
		Shout = TEXT("Officier tombé");
	}

	FString Text = FString::Printf(TEXT("%s : %d/%d"), *Squad->Troop->DisplayName.ToString(), Squad->InRanks, Squad->StartCount);
	if (Squad->Fleeing > 0)
	{
		Text += FString::Printf(TEXT(" (%d fuient)"), Squad->Fleeing);
	}
	Text += FString::Printf(TEXT("\nmoral %d · tension %d %%"), FMath::RoundToInt(Squad->AverageMorale), FMath::RoundToInt(Squad->AverageStress * 100.f));
	if (!Shout.IsEmpty())
	{
		Text += TEXT("\n") + Shout;
	}
	Label->SetText(FText::FromString(Text));
}

void AABSquadActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	const FABSquadState* Squad = Battle ? Battle->FindSquad(SquadId) : nullptr;
	if (!Squad || !Squad->Troop)
	{
		return;
	}

	FighterTransforms.Reset();
	OfficerTransforms.Reset();
	StandardTransforms.Reset();
	FleeingTransforms.Reset();
	DeadTransforms.Reset();

	const float Z = GetActorLocation().Z;
	const float Alpha = FMath::Clamp(Battle->GetStepAlpha(), 0.f, 1.f);
	const FVector Scale = Squad->Troop->SoldierScale;
	// Les formes du moteur font 100 cm de haut, centrées : on les remonte de moitié.
	const float HalfHeight = 50.f * Scale.Z;

	for (int32 Id : Squad->Members)
	{
		const FABSoldier* S = Battle->FindSoldier(Id);
		if (!S || S->Act == EABSoldierAct::Gone)
		{
			continue;
		}
		// Position lissée entre deux pas de simulation.
		const FVector2D P = FMath::Lerp(S->PrevPosition, S->Position, Alpha);
		const FRotator Rot(0.f, S->Facing, 0.f);

		if (S->Act == EABSoldierAct::Dead)
		{
			// Couché au sol.
			DeadTransforms.Add(FTransform(FRotator(90.f, S->Facing, 0.f), FVector(P, Z + 30.f), Scale));
			continue;
		}
		if (S->Act == EABSoldierAct::Flee)
		{
			FleeingTransforms.Add(FTransform(Rot, FVector(P, Z + HalfHeight), Scale));
			continue;
		}
		switch (S->Place)
		{
		case EABPlace::Officer:
			OfficerTransforms.Add(FTransform(Rot, FVector(P, Z + 115.f), FVector(0.6f, 0.6f, 2.3f)));
			break;
		case EABPlace::Standard:
			// Une hampe haute et fine, qu'on voit de loin.
			StandardTransforms.Add(FTransform(Rot, FVector(P, Z + 200.f), FVector(0.15f, 0.15f, 4.f)));
			FighterTransforms.Add(FTransform(Rot, FVector(P, Z + HalfHeight), Scale));
			break;
		default:
			FighterTransforms.Add(FTransform(Rot, FVector(P, Z + HalfHeight), Scale));
			break;
		}

		// Débogage (touche V) : cônes de vision.
		if (Battle->DebugVisionLevel >= 2 || (Battle->DebugVisionLevel == 1 && S->Place == EABPlace::Officer))
		{
			DrawVision(*S, FVector(P, Z));
		}
	}

	// On redonne toutes les positions d'un coup (peu de soldats : plus simple que de suivre chaque instance).
	auto Apply = [](UInstancedStaticMeshComponent* Comp, const TArray<FTransform>& Transforms)
	{
		Comp->ClearInstances();
		if (Transforms.Num() > 0)
		{
			Comp->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		}
	};
	Apply(Fighters, FighterTransforms);
	Apply(Officers, OfficerTransforms);
	Apply(Standards, StandardTransforms);
	Apply(Fleeing, FleeingTransforms);
	Apply(Dead, DeadTransforms);

	// L'étiquette suit le centre de la troupe et regarde la caméra.
	SetActorLocation(FVector(Squad->Centroid, Z));
	if (bShowLabel)
	{
		UpdateLabel();
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				Label->SetWorldRotation((-PC->PlayerCameraManager->GetCameraRotation().Vector()).Rotation());
			}
		}
	}
}
