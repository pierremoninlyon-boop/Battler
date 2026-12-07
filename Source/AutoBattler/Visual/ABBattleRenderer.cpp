#include "Visual/ABBattleRenderer.h"
#include "Data/ABEquipment.h"
#include "Data/ABTroopData.h"
#include "Data/ABBehaviorTuning.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "DrawDebugHelpers.h"
#include "Math/RotationMatrix.h"
#include "Misc/App.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// Une instance qui ne sert pas à cette image : minuscule et sous le sol (plus simple et moins cher que de la retirer).
	const FTransform HiddenInstance(FQuat::Identity, FVector(0.f, 0.f, -100000.f), FVector(0.001f));

	// Durée des gestes (secondes de bataille).
	constexpr float LungeTime = 0.35f;	// élan d'un coup porté
	constexpr float FallTime = 0.5f;	// chute

	// Message de l'écran réservé aux temps du test de charge (toujours le même : il se remplace).
	constexpr int32 StatsMessageKey = 0xAB57A7;
}

AABBattleRenderer::AABBattleRenderer()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

int32 AABBattleRenderer::GetBucket(UStaticMesh* Mesh, const FLinearColor& Color, bool bShadow)
{
	const TPair<UStaticMesh*, uint32> Key(Mesh, GetTypeHash(Color));
	if (const int32* Found = BucketIndex.Find(Key))
	{
		return *Found;
	}

	UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(this);
	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetCastShadow(bShadow);
	Comp->SetupAttachment(RootComponent);
	Comp->SetUsingAbsoluteLocation(true);
	Comp->SetUsingAbsoluteRotation(true);
	Comp->SetUsingAbsoluteScale(true);
	Comp->SetStaticMesh(Mesh);
	if (!BaseMaterial)
	{
		// Le matériau de base des formes du moteur a un paramètre « Color ».
		BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Mat->SetVectorParameterValue(TEXT("Color"), Color);
		Comp->SetMaterial(0, Mat);
	}
	Comp->RegisterComponent();
	AddInstanceComponent(Comp);
	BucketComponents.Add(Comp);

	FBucket& Bucket = Buckets.AddDefaulted_GetRef();
	Bucket.Comp = Comp;
	const int32 Index = Buckets.Num() - 1;
	BucketIndex.Add(Key, Index);
	return Index;
}

void AABBattleRenderer::Flush(FBucket& Bucket)
{
	UInstancedStaticMeshComponent* Comp = Bucket.Comp;
	TArray<FTransform>& T = Bucket.Transforms;
	const int32 N = T.Num();
	const int32 Count = Comp->GetInstanceCount();
	if (N == 0 && Count == 0)
	{
		return;
	}

	// Beaucoup moins d'instances qu'avant (nouvelle bataille, armée décimée) : on repart de zéro une fois.
	if (Count > 256 && N < Count / 4)
	{
		Comp->ClearInstances();
		if (N > 0)
		{
			Comp->AddInstances(T, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		}
		return;
	}

	// Plus d'instances qu'avant : on ajoute seulement celles qui manquent.
	if (N > Count)
	{
		const TArray<FTransform> Tail(T.GetData() + Count, N - Count);
		Comp->AddInstances(Tail, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		if (Count == 0)
		{
			return;
		}
	}
	// Moins : les instances en trop sont cachées, prêtes à resservir.
	while (T.Num() < Count)
	{
		T.Add(HiddenInstance);
	}
	// Mise à jour en place, en un seul envoi à la carte graphique.
	Comp->BatchUpdateInstancesTransforms(0, T, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ true, /*bTeleport*/ true);
}

void AABBattleRenderer::OnBattleReset()
{
	// Nouvelles troupes, nouveaux soldats : on oubliera les gestes en cours au prochain affichage.
	SquadBuckets.Reset();
	Anims.Reset();
}

void AABBattleRenderer::RebuildSquadCache(const UABBattleSubsystem& Battle)
{
	if (!CylinderMesh)
	{
		CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}
	if (ShieldBucket == INDEX_NONE)
	{
		ShieldBucket = GetBucket(CubeMesh, ShieldColor, true);
		SpearBucket = GetBucket(CylinderMesh, SpearColor, true);
		ArrowBucket = GetBucket(CylinderMesh, ArrowColor, false);
	}

	SquadBuckets.Reset();
	for (const FABSquadState& Squad : Battle.GetSquads())
	{
		FSquadBuckets& SB = SquadBuckets.AddDefaulted_GetRef();
		if (!Squad.Troop || !Squad.Troop->SoldierMesh)
		{
			continue;
		}
		UStaticMesh* Mesh = Squad.Troop->SoldierMesh;
		const FLinearColor TeamColor = Squad.Team == 0 ? TeamColor0 : TeamColor1;
		SB.Fighters = GetBucket(Mesh, TeamColor, true);
		// L'officier monté a la forme et la taille d'un cavalier (seule sa couleur le distingue) ; à pied, une haute colonne.
		SB.Officers = GetBucket(Squad.Troop->bMounted ? Mesh : CylinderMesh.Get(), OfficerColor, true);
		SB.Fleeing = GetBucket(Mesh, FMath::Lerp(TeamColor, FLinearColor(0.35f, 0.35f, 0.35f), 0.7f), true);
		SB.Dead = GetBucket(Mesh, DeadColor, false);
	}
}

void AABBattleRenderer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	if (!Battle)
	{
		return;
	}
	if (!bBound)
	{
		Battle->OnBattleReset.AddUObject(this, &AABBattleRenderer::OnBattleReset);
		bBound = true;
	}

	const double StartTime = FPlatformTime::Seconds();

	const TArray<FABSquadState>& Squads = Battle->GetSquads();
	const TArray<FABSoldier>& Soldiers = Battle->GetSoldiers();
	if (SquadBuckets.Num() != Squads.Num() || ShieldBucket == INDEX_NONE)
	{
		RebuildSquadCache(*Battle);
	}
	if (Anims.Num() != Soldiers.Num())
	{
		Anims.SetNum(Soldiers.Num());
	}

	for (FBucket& Bucket : Buckets)
	{
		Bucket.Transforms.Reset();
	}

	// Position lissée entre deux pas de simulation, et l'instant affiché (en temps de bataille).
	const float Alpha = FMath::Clamp(Battle->GetStepAlpha(), 0.f, 1.f);
	const float Now = Battle->GetBattleTime() + Alpha * UABBattleSubsystem::StepSeconds;

	for (const FABSoldier& S : Soldiers)
	{
		if (S.Act == EABSoldierAct::Gone || !Squads.IsValidIndex(S.SquadId) || SquadBuckets[S.SquadId].Fighters == INDEX_NONE)
		{
			continue;
		}
		DrawSoldier(*Battle, Squads[S.SquadId], S, Alpha, Now, DeltaSeconds);
	}
	DrawProjectilesAndPavises(*Battle, Alpha);

	for (FBucket& Bucket : Buckets)
	{
		Flush(Bucket);
	}

	UpdateLabels(*Battle);

	LastUpdateMs = static_cast<float>((FPlatformTime::Seconds() - StartTime) * 1000.0);
	ShowStats(*Battle);
}

void AABBattleRenderer::DrawSoldier(const UABBattleSubsystem& Battle, const FABSquadState& Squad, const FABSoldier& S, float Alpha, float Now, float DeltaSeconds)
{
	const UABTroopData* Troop = Squad.Troop;
	const FSquadBuckets& SB = SquadBuckets[Squad.Id];
	FSoldierAnim& Anim = Anims[S.Id];
	const bool bMounted = Troop->bMounted;

	const FVector2D P = FMath::Lerp(S.PrevPosition, S.Position, Alpha);
	const float Gnd = GroundZ + Battle.GetGroundHeight(P);	// le sol sous ses pieds
	const float Yaw = FMath::DegreesToRadians(S.Facing);
	const FVector2D Fwd(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const FVector2D Right(-Fwd.Y, Fwd.X);

	// Taille du corps. Les formes du moteur font 100 cm de haut, centrées.
	const bool bFootOfficer = S.Place == EABPlace::Officer && !bMounted;
	const FVector Scale = bFootOfficer ? FVector(0.6f, 0.6f, 2.3f) : Troop->SoldierScale;
	const float HalfHeight = 50.f * Scale.Z;

	// --- Tombé : il bascule en arrière puis reste couché. ---
	if (S.IsFallen())
	{
		if (!Anim.bWasFallen)
		{
			Anim.bWasFallen = true;
			Anim.FallStart = Now;
		}
		float K = bAnimate ? FMath::Clamp((Now - Anim.FallStart) / FallTime, 0.f, 1.f) : 1.f;
		K = 1.f - FMath::Square(1.f - K);	// rapide au début, freine en touchant le sol
		const FRotator Rot(90.f * K, S.Facing, 0.f);
		const FVector Feet(P, Gnd + 30.f * K);
		Buckets[SB.Dead].Transforms.Add(FTransform(Rot, Feet + Rot.RotateVector(FVector(0.f, 0.f, HalfHeight)), Scale));
		return;
	}
	Anim.bWasFallen = false;

	// --- Gestes (purement visuels) ---
	float Pitch = 0.f;		// négatif = penché en avant
	float Roll = 0.f;
	float Bob = 0.f;		// rebond vertical (cm)
	float Push = 0.f;		// décalage vers l'avant (cm), négatif = en arrière
	if (bAnimate)
	{
		// Marche / course / galop : le pas avance avec la distance parcourue.
		const float Stride = bMounted ? 320.f : 150.f;		// cm par cycle complet
		Anim.WalkPhase = FMath::Fmod(Anim.WalkPhase + S.Speed * DeltaSeconds / Stride * UE_TWO_PI, UE_TWO_PI);
		const float Moving = FMath::Clamp(S.Speed / 100.f, 0.f, 1.f);
		const float Wave = FMath::Sin(Anim.WalkPhase);
		if (bMounted)
		{
			Bob = FMath::Abs(Wave) * 10.f * Moving;
			Pitch += FMath::Sin(2.f * Anim.WalkPhase) * 3.f * Moving;	// le cheval tangue
		}
		else
		{
			Bob = FMath::Abs(Wave) * 5.f * Moving;
			Roll += Wave * 3.f * Moving;								// se dandine d'un pied sur l'autre
		}

		// Fuit : penché en avant.
		if (S.Act == EABSoldierAct::Flee)
		{
			Pitch -= 10.f;
		}
		// Frappe : un élan vers l'avant puis retour.
		const float SinceStrike = Now - S.LastStrikeTime;
		if (SinceStrike >= 0.f && SinceStrike < LungeTime)
		{
			const float K = FMath::Sin(UE_PI * SinceStrike / LungeTime);
			Pitch -= 14.f * K;
			Push += (bMounted ? 10.f : 25.f) * K;
		}
		// Repoussé : recule et se penche en arrière.
		if (S.StaggerTimer > 0.f)
		{
			Pitch += 10.f;
			Push -= 15.f;
		}
		// Sonné : titube.
		if (S.StunTimer > 0.f)
		{
			Roll += FMath::Sin(Now * 9.f + S.Id) * 7.f;
		}
		// Jeté à terre (pour quelques secondes) : presque couché.
		if (S.KnockdownTimer > 0.f)
		{
			Pitch = 75.f;
			Roll = 0.f;
			Bob = 0.f;
		}
	}

	// Le corps pivote autour des pieds, pas de son centre.
	const FRotator Rot(Pitch, S.Facing, Roll);
	const FVector Shift(Fwd * Push, Bob);
	const FVector Feet = FVector(P, Gnd) + Shift;
	const FTransform Body(Rot, Feet + Rot.RotateVector(FVector(0.f, 0.f, HalfHeight)), Scale);

	if (S.Act == EABSoldierAct::Flee)
	{
		Buckets[SB.Fleeing].Transforms.Add(Body);
	}
	else if (S.Place == EABPlace::Officer)
	{
		Buckets[SB.Officers].Transforms.Add(Body);
	}
	else
	{
		Buckets[SB.Fighters].Transforms.Add(Body);
	}

	// La lance (fantassins seulement) : le cylindre du moteur fait 100 cm de haut sur 100 de diamètre, axe Z.
	if (S.WeaponSize == EABWeaponSize::Spear && !S.bSidearm && !bMounted && S.Act != EABSoldierAct::Flee)
	{
		const FVector SpearScale(SpearThickness / 100.f, SpearThickness / 100.f, SpearLength / 100.f);
		if (S.bSpearLowered)
		{
			// Couchée : pointe vers l'avant (tangage −90° : l'axe Z du cylindre passe sur l'avant), à hauteur de poitrine,
			// le talon un peu derrière lui. Elle suit l'élan du coup.
			const FVector2D Mid = P + Fwd * (SpearLength * 0.5f - 80.f) + Right * 20.f;
			Buckets[SpearBucket].Transforms.Add(FTransform(FRotator(-90.f, S.Facing, 0.f), FVector(Mid, Gnd + 130.f) + Shift, SpearScale));
		}
		else
		{
			// Levée : droite à côté de lui, le talon au sol.
			const FVector2D At = P + Right * 25.f;
			Buckets[SpearBucket].Transforms.Add(FTransform(FRotator(0.f, S.Facing, 0.f), FVector(At, Gnd + SpearLength * 0.5f) + Shift, SpearScale));
		}
	}

	// Le bouclier, là où la simulation le place (baissé devant le torse, ou levé au-dessus de la tête).
	FVector ShieldCenter, ShieldNormal;
	float ShieldHalf;
	if (Battle.GetShield(S, ShieldCenter, ShieldNormal, ShieldHalf))
	{
		// Le cube du moteur fait 100 cm : épaisseur 4 cm, largeur et hauteur selon la taille du bouclier.
		const FVector At = ShieldCenter + FVector(P - S.Position, Gnd) + Shift;
		const FRotator ShieldRot = FRotationMatrix::MakeFromX(ShieldNormal).Rotator();
		Buckets[ShieldBucket].Transforms.Add(FTransform(ShieldRot, At, FVector(0.04f, ShieldHalf * 2.f / 100.f, ShieldHalf * 2.3f / 100.f)));
	}

	// Débogage (touche V) : cônes de vision.
	if (Battle.DebugVisionLevel >= 2 || (Battle.DebugVisionLevel == 1 && S.Place == EABPlace::Officer))
	{
		DrawVision(Battle, S, FVector(P, Gnd));
	}
}

void AABBattleRenderer::DrawProjectilesAndPavises(const UABBattleSubsystem& Battle, float Alpha)
{
	// Les flèches : en vol et plantées (sol, boucliers, soldats).
	TArray<FTransform>& Arrows = Buckets[ArrowBucket].Transforms;
	const FVector ArrowScale(ArrowThickness / 100.f, ArrowThickness / 100.f, ArrowLength / 100.f);
	for (const FABProjectile& Arrow : Battle.GetProjectiles())
	{
		const FVector Tip = (Arrow.bFlying ? FMath::Lerp(Arrow.PrevPosition, Arrow.Position, Alpha) : Arrow.Position) + FVector(0.f, 0.f, GroundZ);
		const FVector Dir = Arrow.Velocity.GetSafeNormal();
		// Le cylindre du moteur est vertical et fait 100 cm de haut sur 100 cm de large : on l'aligne sur la flèche.
		const FRotator ArrowRot = FRotationMatrix::MakeFromZ(Dir).Rotator();
		Arrows.Add(FTransform(ArrowRot, Tip - Dir * (ArrowLength * 0.5f), ArrowScale));
	}

	// Les pavois posés : debout, ou couchés s'ils ont été renversés.
	TArray<FTransform>& PaviseTransforms = Buckets[ShieldBucket].Transforms;
	const FVector Size(0.06f, ABEquipment::PaviseHalfWidth * 2.f / 100.f, ABEquipment::PaviseHeight / 100.f);
	for (const FABPavise& Pav : Battle.GetPavises())
	{
		if (!Pav.bOnGround)
		{
			continue;
		}
		if (Pav.bStanding)
		{
			PaviseTransforms.Add(FTransform(FRotator(0.f, Pav.Facing, 0.f), FVector(Pav.Position, GroundZ + Battle.GetGroundHeight(Pav.Position) + ABEquipment::PaviseHeight * 0.5f), Size));
		}
		else
		{
			PaviseTransforms.Add(FTransform(FRotator(-90.f, Pav.Facing, 0.f), FVector(Pav.Position, GroundZ + Battle.GetGroundHeight(Pav.Position) + 5.f), Size));
		}
	}
}

void AABBattleRenderer::DrawVision(const UABBattleSubsystem& Battle, const FABSoldier& S, const FVector& At) const
{
	// Le cône de vision : net jusqu'à la portée dans le focus, puis la portée baisse vers le dos.
	float Range, Focus, Periphery;
	Battle.GetVision(S, Range, Focus, Periphery);
	const float EdgeRange = Battle.GetTuning() ? Battle.GetTuning()->PeripheryEdgeRange : 0.1f;

	const FColor Color = S.Place == EABPlace::Officer ? FColor(255, 210, 60) : (S.Team == 0 ? FColor(120, 160, 255) : FColor(255, 140, 120));
	const float Thickness = S.Place == EABPlace::Officer ? 6.f : 2.f;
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
		DrawDebugLine(GetWorld(), Prev, P, Color, false, -1.f, 0, Thickness);
		Prev = P;
	}
	DrawDebugLine(GetWorld(), Prev, Base, Color, false, -1.f, 0, Thickness);
}

void AABBattleRenderer::UpdateLabels(const UABBattleSubsystem& Battle)
{
	const TArray<FABSquadState>& Squads = Battle.GetSquads();

	// Une étiquette par troupe, créée la première fois qu'il en faut une, réutilisée ensuite.
	while (Labels.Num() < Squads.Num())
	{
		UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
		Label->SetupAttachment(RootComponent);
		Label->SetUsingAbsoluteLocation(true);
		Label->SetUsingAbsoluteRotation(true);
		Label->SetHorizontalAlignment(EHTA_Center);
		Label->SetVerticalAlignment(EVRTA_TextBottom);
		Label->SetWorldSize(160.f);
		Label->RegisterComponent();
		AddInstanceComponent(Label);
		Labels.Add(Label);
		LabelTexts.AddDefaulted();
	}

	FRotator FaceCamera = FRotator::ZeroRotator;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			FaceCamera = (-PC->PlayerCameraManager->GetCameraRotation().Vector()).Rotation();
		}
	}

	for (int32 i = 0; i < Labels.Num(); ++i)
	{
		UTextRenderComponent* Label = Labels[i];
		const FABSquadState* Squad = Squads.IsValidIndex(i) ? &Squads[i] : nullptr;
		const bool bVisible = bShowLabels && Squad && Squad->Troop;
		if (Label->IsVisible() != bVisible)
		{
			Label->SetVisibility(bVisible);
		}
		if (!bVisible)
		{
			continue;
		}

		FString Shout;
		const FABSoldier* Officer = Battle.FindSoldier(Squad->OfficerId);
		if (Officer && Officer->IsActive())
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
		if (Squad->bNeutral)
		{
			Text += TEXT("\nen marche (loin de l'ennemi)");
		}
		if (!Shout.IsEmpty())
		{
			Text += TEXT("\n") + Shout;
		}
		// Refaire le texte coûte cher : seulement s'il a changé.
		if (Text != LabelTexts[i])
		{
			LabelTexts[i] = Text;
			Label->SetText(FText::FromString(Text));
			Label->SetTextRenderColor((Squad->Team == 0 ? TeamColor0 : TeamColor1).ToFColor(true));
		}
		Label->SetWorldLocationAndRotation(FVector(Squad->Centroid, GroundZ + Battle.GetGroundHeight(Squad->Centroid) + 500.f), FaceCamera);
	}
}

void AABBattleRenderer::ShowStats(const UABBattleSubsystem& Battle) const
{
	if (!GEngine || !Battle.bShowStats)
	{
		return;
	}
	int32 Standing = 0;
	for (const FABSoldier& S : Battle.GetSoldiers())
	{
		Standing += S.IsAlive() ? 1 : 0;
	}
	const float RealDelta = static_cast<float>(FApp::GetDeltaTime());
	const IConsoleVariable* GridVar = IConsoleManager::Get().FindConsoleVariable(TEXT("ab.Grille"));
	const bool bGrid = !GridVar || GridVar->GetInt() != 0;
	const FString SpeedText = Battle.IsBattleRunning()
		? FString::Printf(TEXT("%d %%"), FMath::RoundToInt(Battle.GetRealtimeRatio() * 100.f))
		: FString(TEXT("en attente"));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Soldats : %d (%d debout), troupes : %d | simulation : %.1f ms par pas (grille %s) | bataille à %s de sa vitesse | affichage : %.1f ms | %d images/s"),
		Battle.GetSoldiers().Num(), Standing, Battle.GetSquads().Num(), Battle.GetStepMs(), bGrid ? TEXT("oui") : TEXT("non"), *SpeedText,
		LastUpdateMs, RealDelta > 0.f ? FMath::RoundToInt(1.f / RealDelta) : 0));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey + 1, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Détail d'un pas : vue %.1f ms | décisions %.1f ms | ordres des officiers %.1f ms | déplacements %.1f ms | combat et tir %.1f ms | flèches %.1f ms | reste %.1f ms"),
		Battle.GetPhaseMs(0), Battle.GetPhaseMs(5), Battle.GetPhaseMs(6), Battle.GetPhaseMs(1), Battle.GetPhaseMs(2), Battle.GetPhaseMs(3), Battle.GetPhaseMs(4)));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey + 2, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Cartes : chaleur+cartes %.1f ms | troupes %.1f ms | formations %.1f ms | neutre %.1f ms"),
		Battle.GetPhaseMs(7), Battle.GetPhaseMs(8), Battle.GetPhaseMs(9), Battle.GetPhaseMs(10)));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey + 3, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Chaleur, par rafraîchissement : préparation+brouillard %.1f ms | empreintes %.1f ms | blobs %.1f ms | contrôle %.1f ms"),
		Battle.GetHeatSubMs(0), Battle.GetHeatSubMs(1), Battle.GetHeatSubMs(2), Battle.GetHeatSubMs(3)));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey + 4, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Décisions (%.0f soldats réfléchissent) : cri %.1f ms | officiers et cavaliers %.1f ms | archers %.1f ms | fantassins %.1f ms"),
		Battle.GetDecideSubMs(4), Battle.GetDecideSubMs(0), Battle.GetDecideSubMs(1), Battle.GetDecideSubMs(2), Battle.GetDecideSubMs(3)));
	GEngine->AddOnScreenDebugMessage(StatsMessageKey + 5, 1.f, FColor::Yellow, FString::Printf(
		TEXT("Archers, détail : menaces proches %.1f ms | recherche des cibles %.1f ms | tirs en pensée %.1f ms"),
		Battle.GetArcherSubMs(0), Battle.GetArcherSubMs(1), Battle.GetArcherSubMs(2)));
}
