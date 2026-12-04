#include "Visual/ABSquadActor.h"
#include "Data/ABEquipment.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "DrawDebugHelpers.h"
#include "Math/RotationMatrix.h"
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
	Fleeing = MakeIsm(this, TEXT("Fleeing"));
	Dead = MakeIsm(this, TEXT("Dead"));
	Shields = MakeIsm(this, TEXT("Shields"));
	Arrows = MakeIsm(this, TEXT("Arrows"));
	Arrows->SetCastShadow(false);
	Spears = MakeIsm(this, TEXT("Spears"));
	for (UInstancedStaticMeshComponent* Comp : { Fighters.Get(), Officers.Get(), Fleeing.Get(), Dead.Get(), Shields.Get(), Arrows.Get(), Spears.Get() })
	{
		Comp->SetupAttachment(RootComponent);
		Comp->SetUsingAbsoluteLocation(true);
		Comp->SetUsingAbsoluteRotation(true);
	}

	// L'étiquette : type, effectif, épuisement, ordre de l'officier. Toujours tournée vers la caméra.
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
	// L'officier monté a la forme et la taille d'un cavalier (seule sa couleur le distingue) ; à pied, une haute colonne.
	SetupInstances(Officers, Squad->Troop->bMounted ? Squad->Troop->SoldierMesh.Get() : Cylinder, OfficerColor);
	SetupInstances(Fleeing, Squad->Troop->SoldierMesh, FMath::Lerp(TeamColor, FLinearColor(0.35f, 0.35f, 0.35f), 0.7f));
	SetupInstances(Dead, Squad->Troop->SoldierMesh, DeadColor);
	SetupInstances(Shields, Cube, ShieldColor);
	SetupInstances(Arrows, Cylinder, ArrowColor);
	SetupInstances(Spears, Cylinder, SpearColor);

	Label->SetTextRenderColor(TeamColor.ToFColor(true));
	Label->SetVisibility(bShowLabel);
}

void AABSquadActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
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
		case EABShout::Shields:    Shout = TEXT("« Boucliers ! »"); break;
		case EABShout::Charge:     Shout = TEXT("« Chargez ! »"); break;
		case EABShout::SpearLine:  Shout = TEXT("« Piques en ligne ! »"); break;
		case EABShout::SpearSquare: Shout = TEXT("« Formez le carré ! »"); break;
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
	Text += FString::Printf(TEXT("\népuisement %d"), FMath::RoundToInt(Squad->AverageExhaustion));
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
	FleeingTransforms.Reset();
	DeadTransforms.Reset();
	ShieldTransforms.Reset();
	SpearTransforms.Reset();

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

		if (S->IsFallen())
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
			if (Squad->Troop->bMounted)
			{
				OfficerTransforms.Add(FTransform(Rot, FVector(P, Z + HalfHeight), Scale));
			}
			else
			{
				OfficerTransforms.Add(FTransform(Rot, FVector(P, Z + 115.f), FVector(0.6f, 0.6f, 2.3f)));
			}
			break;
		default:
			FighterTransforms.Add(FTransform(Rot, FVector(P, Z + HalfHeight), Scale));
			break;
		}

		// La lance (fantassins seulement) : le cylindre du moteur fait 100 cm de haut sur 100 de diamètre, axe Z.
		if (S->WeaponSize == EABWeaponSize::Spear && !S->bSidearm && !Squad->Troop->bMounted)
		{
			const FVector SpearScale(SpearThickness / 100.f, SpearThickness / 100.f, SpearLength / 100.f);
			const FVector2D Fwd(FMath::Cos(FMath::DegreesToRadians(S->Facing)), FMath::Sin(FMath::DegreesToRadians(S->Facing)));
			const FVector2D Right(-Fwd.Y, Fwd.X);
			if (S->bSpearLowered)
			{
				// Couchée : pointe vers l'avant (tangage −90° : l'axe Z du cylindre passe sur l'avant), à hauteur de poitrine,
				// le talon un peu derrière lui.
				const FVector2D Mid = P + Fwd * (SpearLength * 0.5f - 80.f) + Right * 20.f;
				SpearTransforms.Add(FTransform(FRotator(-90.f, S->Facing, 0.f), FVector(Mid, Z + 130.f), SpearScale));
			}
			else
			{
				// Levée : droite à côté de lui, le talon au sol.
				const FVector2D At = P + Right * 25.f;
				SpearTransforms.Add(FTransform(FRotator(0.f, S->Facing, 0.f), FVector(At, Z + SpearLength * 0.5f), SpearScale));
			}
		}

		// Le bouclier, là où la simulation le place (baissé devant le torse, ou levé au-dessus de la tête).
		FVector ShieldCenter, ShieldNormal;
		float ShieldHalf;
		if (Battle->GetShield(*S, ShieldCenter, ShieldNormal, ShieldHalf))
		{
			// Le cube du moteur fait 100 cm : épaisseur 4 cm, largeur et hauteur selon la taille du bouclier.
			const FVector At = ShieldCenter + FVector(P - S->Position, Z);
			const FRotator ShieldRot = FRotationMatrix::MakeFromX(ShieldNormal).Rotator();
			ShieldTransforms.Add(FTransform(ShieldRot, At, FVector(0.04f, ShieldHalf * 2.f / 100.f, ShieldHalf * 2.3f / 100.f)));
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
	Apply(Fleeing, FleeingTransforms);
	Apply(Dead, DeadTransforms);
	Apply(Spears, SpearTransforms);

	// Les flèches tirées par cette troupe : en vol et plantées (sol, boucliers, soldats).
	ArrowTransforms.Reset();
	for (const FABProjectile& Arrow : Battle->GetProjectiles())
	{
		if (Arrow.ShooterSquadId != SquadId)
		{
			continue;
		}
		const FVector Tip = (Arrow.bFlying ? FMath::Lerp(Arrow.PrevPosition, Arrow.Position, Alpha) : Arrow.Position) + FVector(0.f, 0.f, Z);
		const FVector Dir = Arrow.Velocity.GetSafeNormal();
		// Le cylindre du moteur est vertical et fait 100 cm de haut sur 100 cm de large : on l'aligne sur la flèche.
		const FRotator ArrowRot = FRotationMatrix::MakeFromZ(Dir).Rotator();
		ArrowTransforms.Add(FTransform(ArrowRot, Tip - Dir * (ArrowLength * 0.5f),
			FVector(ArrowThickness / 100.f, ArrowThickness / 100.f, ArrowLength / 100.f)));
	}
	Apply(Arrows, ArrowTransforms);

	// Les pavois posés par cette troupe : debout, ou couchés s'ils ont été renversés.
	for (const FABPavise& Pav : Battle->GetPavises())
	{
		if (!Pav.bOnGround || Pav.SquadId != SquadId)
		{
			continue;
		}
		const FVector Size(0.06f, ABEquipment::PaviseHalfWidth * 2.f / 100.f, ABEquipment::PaviseHeight / 100.f);
		if (Pav.bStanding)
		{
			ShieldTransforms.Add(FTransform(FRotator(0.f, Pav.Facing, 0.f), FVector(Pav.Position, Z + ABEquipment::PaviseHeight * 0.5f), Size));
		}
		else
		{
			ShieldTransforms.Add(FTransform(FRotator(-90.f, Pav.Facing, 0.f), FVector(Pav.Position, Z + 5.f), Size));
		}
	}
	Apply(Shields, ShieldTransforms);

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
