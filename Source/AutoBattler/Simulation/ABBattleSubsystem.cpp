#include "Simulation/ABBattleSubsystem.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABBehaviorTuning.h"
#include "Data/ABEquipment.h"
#include "Data/ABTroopData.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABFormation.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Simulation/ABTerrain.h"
#include "Visual/ABBattleRenderer.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"
#include "Async/ParallelFor.h"
#include "DrawDebugHelpers.h"

// « ab.Grille 0 » : recherches sur tous les soldats, comme avant la grille. Sert à vérifier que la grille
// donne exactement la même bataille (même empreinte en fin de bataille).
static TAutoConsoleVariable<int32> CVarUseGrid(
	TEXT("ab.Grille"), 1,
	TEXT("1 = grille spatiale (rapide), 0 = chaque soldat regarde tous les autres (lent, pour comparer)."));

// « ab.Neutre 0 » : pas d'état neutre, chaque soldat réfléchit seul même loin du combat (pour comparer).
static TAutoConsoleVariable<int32> CVarNeutral(
	TEXT("ab.Neutre"), 1,
	TEXT("1 = les troupes loin du combat marchent en bloc (rapide), 0 = chacun réfléchit seul partout."));

// « ab.Parallele 0 » : la vue de chaque soldat est calculée sur un seul cœur. Même résultat, plus lent (pour comparer).
static TAutoConsoleVariable<int32> CVarParallel(
	TEXT("ab.Parallele"), 1,
	TEXT("1 = la vue des soldats est calculée sur tous les cœurs du processeur, 0 = sur un seul (même résultat)."));

// « ab.VueTroupe 0 » : tout le monde voit à CalmRange au calme, comme avant (pour comparer).
static TAutoConsoleVariable<int32> CVarTroopVision(
	TEXT("ab.VueTroupe"), 1,
	TEXT("1 = au calme, chaque soldat voit à la portée de sa troupe (l'officier voit loin), 0 = tous voient à CalmRange."));
#include "Engine/World.h"
#include "Math/RotationMatrix.h"

namespace
{
	// Vecteur unitaire d'un angle en degrés (0 = +X monde).
	FVector2D DirFromYaw(float YawDeg)
	{
		const float R = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(R), FMath::Sin(R));
	}

	float YawFromDir(const FVector2D& Dir)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	}

	// Angle (0 à 180°) entre la direction où regarde le soldat et un point.
	float AngleTo(const FABSoldier& S, const FVector2D& Point)
	{
		return FMath::Abs(FMath::FindDeltaAngleDegrees(S.Facing, YawFromDir(Point - S.Position)));
	}

	const TCHAR* ShoutName(EABShout Shout)
	{
		switch (Shout)
		{
		case EABShout::Advance:    return TEXT("En avant !");
		case EABShout::Hold:       return TEXT("Tenez !");
		case EABShout::FaceThreat: return TEXT("Faites face !");
		case EABShout::Tighten:    return TEXT("Serrez les rangs !");
		case EABShout::FallBack:   return TEXT("Reculez !");
		case EABShout::Shoot:      return TEXT("Tirez !");
		case EABShout::Shields:    return TEXT("Boucliers !");
		case EABShout::Charge:     return TEXT("Chargez !");
		case EABShout::SpearLine:  return TEXT("Piques en ligne !");
		case EABShout::SpearSquare: return TEXT("Formez le carré !");
		default:                   return TEXT("");
		}
	}
}

// =====================================================================
// Mise en place
// =====================================================================

void UABBattleSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UABTerrainSubsystem>();
	Super::Initialize(Collection);
	Terrain = GetWorld()->GetSubsystem<UABTerrainSubsystem>();
}

float UABBattleSubsystem::GetGroundHeight(const FVector2D& P) const
{
	return Terrain ? Terrain->GetHeight(P) : 0.f;
}

void UABBattleSubsystem::ClearBattle()
{
	Squads.Reset();
	Soldiers.Reset();
	Projectiles.Reset();
	Pavises.Reset();
	bRunning = false;
	bOver = false;
	Winner = INDEX_NONE;
	Accumulator = 0.f;
	BattleTime = 0.f;
	HeatW = 0;
	HeatStepCounter = 0;
	FogStepCounter = 0;
	GuardStepCounter = 0;
	NeutralStepCounter = 0;
	OnBattleReset.Broadcast();
}

void UABBattleSubsystem::SetTuning(const UABBehaviorTuning* InTuning)
{
	// Les réglages modifiés dans le menu restent d'une relance à l'autre, tant que le Data Asset ne change pas.
	if (InTuning != SourceTuning)
	{
		SourceTuning = InTuning;
		RuntimeTuning = nullptr;
	}
	Tuning = RuntimeTuning ? RuntimeTuning : InTuning;
}

const UABBehaviorTuning* UABBattleSubsystem::GetSourceTuning() const
{
	return SourceTuning ? SourceTuning.Get() : GetDefault<UABBehaviorTuning>();
}

UABBehaviorTuning* UABBattleSubsystem::GetEditableTuning()
{
	if (!RuntimeTuning)
	{
		RuntimeTuning = DuplicateObject<UABBehaviorTuning>(GetSourceTuning(), this);
		Tuning = RuntimeTuning;
	}
	return RuntimeTuning;
}

void UABBattleSubsystem::ResetTuning()
{
	RuntimeTuning = DuplicateObject<UABBehaviorTuning>(GetSourceTuning(), this);
	Tuning = RuntimeTuning;
}

int32 UABBattleSubsystem::DeployArmy(const UABArmyPreset* Army, int32 Team, const AABDeploymentZone* Zone)
{
	if (!Army || !Zone || Team < 0 || Team > 1)
	{
		UE_LOG(LogAutoBattler, Warning, TEXT("DeployArmy : armée ou zone manquante (équipe %d)"), Team);
		return 0;
	}

	const FTransform ZoneTransform = Zone->GetActorTransform();
	const float ZoneYaw = Zone->GetActorRotation().Yaw;
	TeamHome[Team] = FVector2D(Zone->GetActorLocation().X, Zone->GetActorLocation().Y);
	TeamForward[Team] = DirFromYaw(ZoneYaw);

	// L'afficheur central : un seul pour toute la bataille, créé au premier déploiement.
	if (!IsValid(Renderer))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Renderer = GetWorld()->SpawnActor<AABBattleRenderer>(AABBattleRenderer::StaticClass(), FTransform::Identity, Params);
	}
	if (Renderer)
	{
		Renderer->GroundZ = (Terrain && Terrain->HasTerrain()) ? Terrain->GetReferenceZ() : Zone->GetActorLocation().Z;
	}

	int32 Count = 0;
	for (const FABSquadSpawn& Spawn : Army->Squads)
	{
		const UABTroopData* Troop = Spawn.Troop;
		if (!Troop || Troop->Soldiers <= 0)
		{
			continue;
		}

		FABSquadState Squad;
		Squad.Id = Squads.Num();
		Squad.Team = Team;
		Squad.Troop = Troop;
		Squad.GivenOrders = Spawn.bUseDefaultOrders ? Troop->DefaultOrders : Spawn.Orders;
		const FVector World = ZoneTransform.TransformPosition(FVector(Spawn.Position.X, Spawn.Position.Y, 0.f));
		Squad.Home = FVector2D(World.X, World.Y);
		Squad.HomeFacing = ZoneYaw + Spawn.Facing;
		Squad.Centroid = Squad.Home;

		const FVector2D Forward = DirFromYaw(Squad.HomeFacing);
		const FVector2D Right(-Forward.Y, Forward.X);
		auto ToWorld = [&](const FVector2D& Local) { return Squad.Home + Forward * Local.X + Right * Local.Y; };

		// Les places spéciales font partie de l'effectif.
		// Effectif : celui de la troupe plus le réglage « Effectifs » du menu (à pied et à cheval séparément).
		const UABBehaviorTuning* SizeTuning = Tuning ? Tuning.Get() : GetDefault<UABBehaviorTuning>();
		const int32 TroopSize = FMath::Max(Troop->Soldiers + (Troop->bMounted ? SizeTuning->ExtraMountedSoldiers : SizeTuning->ExtraFootSoldiers), 1);
		const bool bOfficer = Spawn.bHasOfficer && TroopSize >= 3;
		const int32 Fighters = TroopSize - (bOfficer ? 1 : 0);

		TArray<FVector2D> Slots;
		ABFormation::ComputeSlots(EABFormation::Line, Fighters, Troop->Files, Troop->Spacing, Slots);
		const FVector2D Half = ABFormation::HalfExtent(EABFormation::Line, Fighters, Troop->Files, Troop->Spacing);

		// Petites différences entre soldats, toujours les mêmes pour une même troupe.
		FRandomStream SpawnRng(Squad.Id * 7919 + 13);

		auto AddSoldier = [&](EABPlace Place, const FVector2D& Local)
		{
			FABSoldier S;
			S.Id = Soldiers.Num();
			S.SquadId = Squad.Id;
			S.Team = Team;
			S.Place = Place;
			S.Act = EABSoldierAct::Ready;
			S.Position = ToWorld(Local);
			S.PrevPosition = S.Position;
			S.Facing = Squad.HomeFacing;
			S.HitPoints = Troop->HitPoints;
			// Équipement : chacun le sien, tiré autour de la moyenne de sa troupe (voir ABEquipment::Outfit).
			FString Kit;
			ABEquipment::Outfit(*Troop, SpawnRng, S, Kit);
			S.Weight = ABEquipment::Weight(S);
			// Arme secondaire (lanciers) : tirée dans la liste de la troupe, sinon une dague.
			if (Troop->SidearmOptions.Num() > 0)
			{
				const FABWeaponOption& Side = Troop->SidearmOptions[SpawnRng.RandRange(0, Troop->SidearmOptions.Num() - 1)];
				S.SidearmSize = Side.Size;
				S.SidearmHead = Side.Head;
			}
			UE_LOG(LogAutoBattler, Verbose, TEXT("%s n°%d (camp %d) : %s"), *Troop->DisplayName.ToString(), S.Id, Team, *Kit);
			S.Experience = FMath::Clamp(Troop->BaseExperience + SpawnRng.FRandRange(-0.1f, 0.1f) + (Place == EABPlace::Officer ? 0.3f : 0.f), 0.f, 1.f);
			S.Ammo = Troop->Ammo;
			S.Goal = S.Position;
			Squad.Members.Add(S.Id);
			if (Place == EABPlace::Officer) { Squad.OfficerId = S.Id; }
			Soldiers.Add(S);
		};

		for (const FVector2D& Slot : Slots)
		{
			AddSoldier(EABPlace::Fighter, Slot);
		}
		// L'officier fait partie de la ligne, juste en retrait derrière ses hommes (à cheval : au centre).
		if (bOfficer)
		{
			AddSoldier(EABPlace::Officer, Troop->bMounted ? FVector2D::ZeroVector : FVector2D(-(Tuning ? Tuning.Get() : GetDefault<UABBehaviorTuning>())->OfficerSetBack, 0.f));
		}
		Squad.StartCount = Squad.Members.Num();
		Squads.Add(Squad);

		++Count;
	}

	UpdateSquads();
	UE_LOG(LogAutoBattler, Log, TEXT("Équipe %d : %d troupes déployées"), Team, Count);
	return Count;
}

void UABBattleSubsystem::StartBattle(int32 Seed)
{
	if (bRunning)
	{
		return;
	}
	if (!Tuning)
	{
		if (!DefaultTuning)
		{
			DefaultTuning = NewObject<UABBehaviorTuning>(this);
		}
		Tuning = DefaultTuning;
	}

	Rng.Initialize(Seed);
	Accumulator = 0.f;
	BattleTime = 0.f;
	bOver = false;
	Winner = INDEX_NONE;
	for (FABSoldier& S : Soldiers)
	{
		if (S.Act == EABSoldierAct::Ready)
		{
			S.Act = EABSoldierAct::Hold;
			// Tout le monde ne réagit pas au même instant.
			S.DecisionTimer = Rng.FRandRange(0.f, Tuning->DecisionInterval);
			// Son propre seuil de rupture : les plus fragiles partent d'abord, les vétérans tiennent plus longtemps.
			// Départ : l'expérience l'abaisse, l'équipement fixe le minimum.
			S.Exhaustion = FMath::Max(ExhaustionFloor(S), Tuning->StartExhaustion * (1.f - S.Experience) + Rng.FRandRange(0.f, Tuning->StartSpread));
			S.BreakPoint = FMath::Min(98.f, Tuning->BreakExhaustion + Rng.FRandRange(-1.f, 1.f) * Tuning->BreakSpread + S.Experience * Tuning->BreakSpread);
			S.ReloadTimer = Rng.FRandRange(0.f, 2.f);
			S.AttackTimer = Rng.FRandRange(0.f, 1.f);
		}
	}
	for (FABSquadState& Squad : Squads)
	{
		Squad.ShoutTimer = Rng.FRandRange(0.f, Tuning->ShoutInterval);
	}
	BuildGrid();
	InitInfluence();
	BuildHeat();
	AssignGuards();
	bRunning = true;
	UE_LOG(LogAutoBattler, Log, TEXT("Bataille lancée, graine %d"), Seed);
}

void UABBattleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UpdateOverlay();
	DrawHeatDebug();
	if (!bRunning)
	{
		return;
	}

	// Pas fixe : le résultat ne dépend pas du nombre d'images par seconde.
	// On borne le retard rattrapé pour ne pas geler le jeu après une pause du débogueur.
	Accumulator = FMath::Min(Accumulator + DeltaTime, 1.f);
	const double FrameStart = FPlatformTime::Seconds();
	int32 Steps = 0;
	while (Accumulator >= StepSeconds)
	{
		const double StepStart = FPlatformTime::Seconds();
		SimulateStep(StepSeconds);
		++Steps;
		Accumulator -= StepSeconds;
		const float Ms = static_cast<float>((FPlatformTime::Seconds() - StepStart) * 1000.0);
		StepMs = StepMs <= 0.f ? Ms : FMath::Lerp(StepMs, Ms, 0.1f);

		// Si le calcul ne suit plus, la bataille ralentit au lieu de geler l'image.
		// Le résultat ne change pas : chaque pas reste identique, il arrive juste plus tard.
		if (FPlatformTime::Seconds() - FrameStart > 0.05)
		{
			Accumulator = FMath::Fmod(Accumulator, StepSeconds);
			break;
		}
	}

	// Vitesse réelle de la bataille, mesurée sur une seconde.
	WindowSimulated += Steps * StepSeconds;
	WindowElapsed += DeltaTime;
	if (WindowElapsed >= 1.f)
	{
		RealtimeRatio = WindowSimulated / WindowElapsed;
		WindowSimulated = 0.f;
		WindowElapsed = 0.f;
	}
}

TStatId UABBattleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UABBattleSubsystem, STATGROUP_Tickables);
}

// =====================================================================
// Le pas de simulation
// =====================================================================

void UABBattleSubsystem::SimulateStep(float Dt)
{
	BattleTime += Dt;

	// DIAGNOSTIC TEMPORAIRE (archers immobiles qui ne tirent pas) : état des troupes de tir toutes les 3 s.
	if (FMath::FloorToInt((BattleTime - Dt) / 3.f) != FMath::FloorToInt(BattleTime / 3.f))
	{
		for (const FABSquadState& Squad : Squads)
		{
			if (!Squad.Troop || Squad.Troop->Range <= 0.f)
			{
				continue;
			}
			int32 Counts[16] = {};
			int32 Posted = 0, WithTarget = 0, Paused = 0, Ammo = 0, N = 0;
			float SumHit = 0.f, SumExh = 0.f, SumSpeed = 0.f, SumReload = 0.f;
			for (int32 Id : Squad.Members)
			{
				const FABSoldier& M = Soldiers[Id];
				if (!M.IsAlive() || M.Place != EABPlace::Fighter)
				{
					continue;
				}
				++N;
				Counts[FMath::Clamp(static_cast<int32>(M.Act), 0, 15)]++;
				Posted += M.bPosted ? 1 : 0;
				WithTarget += Soldiers.IsValidIndex(M.TargetId) ? 1 : 0;
				Paused += M.PauseTimer > 0.f ? 1 : 0;
				Ammo += M.Ammo;
				SumHit += M.HitEstimate;
				SumExh += M.Exhaustion;
				SumSpeed += M.Speed;
				SumReload += M.ReloadTimer;
			}
			if (N == 0)
			{
				continue;
			}
			UE_LOG(LogAutoBattler, Log, TEXT("[DIAG %.1f s] Archers troupe %d (camp %d) : %d soldats | Tient %d Avance %d Tire %d Recule %d Combat %d Fuit %d | posté %d, cible %d, en pause %d | chance moy %.2f (seuil %.2f), épuis. moy %.0f, vitesse moy %.0f, recharge moy %.1f, flèches %d | cri %d cible %d | projectiles en vol %d"),
				BattleTime, Squad.Id, Squad.Team, N,
				Counts[static_cast<int32>(EABSoldierAct::Hold)], Counts[static_cast<int32>(EABSoldierAct::Advance)],
				Counts[static_cast<int32>(EABSoldierAct::Shoot)], Counts[static_cast<int32>(EABSoldierAct::FallBack)],
				Counts[static_cast<int32>(EABSoldierAct::Fight)], Counts[static_cast<int32>(EABSoldierAct::Flee)],
				Posted, WithTarget, Paused, SumHit / N, Tuning->ShootThreshold, SumExh / N, SumSpeed / N, SumReload / N, Ammo,
				static_cast<int32>(Squad.Shout), Squad.ShoutTargetId, Projectiles.Num());
		}
	}

	for (FABSoldier& S : Soldiers)
	{
		S.PrevPosition = S.Position;
	}
	// Chronomètre de chaque phase (test de charge).
	double PhaseStart = FPlatformTime::Seconds();
	double PhaseTime[PhaseCount] = {};
	auto Lap = [&PhaseStart, &PhaseTime](int32 Phase)
	{
		const double Now = FPlatformTime::Seconds();
		PhaseTime[Phase] += Now - PhaseStart;
		PhaseStart = Now;
	};

	BuildGrid();
	Lap(4);
	BuildHeat();
	Lap(7);
	UpdateSquads();
	Lap(8);
	UpdateFormations();
	Lap(9);
	UpdateLeadership(Dt);
	UpdateNeutral(Dt);
	Lap(10);

	// 1. Les officiers crient leurs ordres.
	for (FABSquadState& Squad : Squads)
	{
		Squad.ShoutTimer -= Dt;
		if (Squad.ShoutTimer <= 0.f)
		{
			Squad.ShoutTimer += Squad.ShoutPace;
			// Loin du combat, l'officier n'a rien à crier : il mène la marche (UpdateNeutral).
			if (!Squad.bNeutral)
			{
				OfficerShouts(Squad);
			}
		}
	}
	Lap(6);

	// 2. Chaque soldat regarde et décide, à son rythme (temps de réaction).
	// a) Qui réfléchit à ce pas ? (Les troupes en état neutre suivent leur officier.)
	Thinkers.Reset();
	for (FABSoldier& S : Soldiers)
	{
		if (!S.IsAlive())
		{
			continue;
		}
		S.DecisionTimer -= Dt;
		S.AlertTimer -= Dt;
		S.CryTimer -= Dt;
		const bool bThinks = S.DecisionTimer <= 0.f;
		if (bThinks)
		{
			// Le rythme continue même en état neutre : en sortant, chacun garde son propre décalage.
			S.DecisionTimer += Tuning->DecisionInterval;
		}
		if (FollowsNeutralSquad(S))
		{
			ApplyNeutral(S);
		}
		else if (bThinks)
		{
			Thinkers.Add(S.Id);
		}
	}
	Lap(5);
	// b) Ils regardent tous en même temps, sur tous les cœurs du processeur : chacun ne fait que lire les autres
	//    et n'écrit que dans sa propre perception, donc le résultat ne dépend pas de l'ordre ni du nombre de cœurs.
	ParallelFor(Thinkers.Num(), [this](int32 i)
	{
		Perceive(Soldiers[Thinkers[i]]);
	}, CVarParallel.GetValueOnGameThread() == 0 ? EParallelForFlags::ForceSingleThread : EParallelForFlags::None);
	Lap(0);
	const double CryStart = FPlatformTime::Seconds();
	// Celui qui voit l'ennemi crie : ses camarades proches se tournent vers lui (au plus une fois par CryInterval).
	// Dans l'ordre des Id, après la vue : le résultat ne dépend pas du nombre de cœurs.
	for (const int32 Id : Thinkers)
	{
		FABSoldier& Crier = Soldiers[Id];
		if (!Crier.bSeesEnemy || Crier.CryTimer > 0.f)
		{
			continue;
		}
		Crier.CryTimer = Tuning->CryInterval;
		FABNearList Heard;
		GatherNear(Crier.Position, Tuning->CryRadius, Heard);
		for (const int32 HeardId : Heard)
		{
			FABSoldier& O = Soldiers[HeardId];
			if (O.Team == Crier.Team && O.IsActive() && !O.bSeesEnemy && O.AlertTimer < Tuning->AlertDuration * 0.5f
				&& FVector2D::Distance(O.Position, Crier.Position) <= Tuning->CryRadius)
			{
				O.AlertTimer = Tuning->AlertDuration;
				O.AlertTargetId = Crier.NearestSeenEnemy;
			}
		}
	}
	// c) Puis ils décident, un par un, dans l'ordre (les décisions tirent au hasard et se lisent entre elles).
	// Chronométré par rôle (cri, officiers et cavaliers, archers, fantassins) pour savoir où passe le temps.
	ArcherAcc[0] = ArcherAcc[1] = ArcherAcc[2] = 0.0;
	double RoleTime[4] = { FPlatformTime::Seconds() - CryStart, 0.0, 0.0, 0.0 };
	for (const int32 Id : Thinkers)
	{
		FABSoldier& Thinker = Soldiers[Id];
		const int32 Role = (Thinker.Place != EABPlace::Fighter || IsMounted(Thinker)) ? 1 : (IsRanged(Thinker) ? 2 : 3);
		const double RoleStart = FPlatformTime::Seconds();
		Decide(Thinker);
		RoleTime[Role] += FPlatformTime::Seconds() - RoleStart;
	}
	for (int32 Role = 0; Role < 4; ++Role)
	{
		const float Ms = static_cast<float>(RoleTime[Role] * 1000.0);
		DecideSubMs[Role] = DecideSubMs[Role] <= 0.f ? Ms : FMath::Lerp(DecideSubMs[Role], Ms, 0.1f);
	}
	DecideSubMs[4] = static_cast<float>(Thinkers.Num());
	for (int32 Bucket = 0; Bucket < 3; ++Bucket)
	{
		const float Ms = static_cast<float>(ArcherAcc[Bucket] * 1000.0);
		ArcherSubMs[Bucket] = ArcherSubMs[Bucket] <= 0.f ? Ms : FMath::Lerp(ArcherSubMs[Bucket], Ms, 0.1f);
	}

	Lap(5);

	// 3. Blessures, déplacements, coups, tirs, épuisement.
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsAlive())
		{
			UpdateWounds(S, Dt);
		}
		if (S.IsAlive())
		{
			UpdateArmorCare(S, Dt);
			UpdatePavise(S, Dt);
		}
		if (S.IsAlive())
		{
			Move(S, Dt);
			NoteMoved(S);
		}
	}
	Lap(1);
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsActive())
		{
			Melee(S, Dt);
			Shoot(S, Dt);
		}
	}
	Lap(2);
	UpdateProjectiles(Dt);
	Lap(3);
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsAlive())
		{
			UpdateExhaustion(S, Dt);
		}
	}

	// 4. Fin de bataille.
	if (!bOver)
	{
		CheckEnd();
	}
	Lap(4);
	for (int32 Phase = 0; Phase < PhaseCount; ++Phase)
	{
		const float Ms = static_cast<float>(PhaseTime[Phase] * 1000.0);
		PhaseMs[Phase] = PhaseMs[Phase] <= 0.f ? Ms : FMath::Lerp(PhaseMs[Phase], Ms, 0.1f);
	}
}

// =====================================================================
// Vision et perception
// =====================================================================

void UABBattleSubsystem::GetVision(const FABSoldier& S, float& OutRange, float& OutFocus, float& OutPeriphery) const
{
	// L'épuisement resserre la vision, progressivement. L'expérience et le rang d'officier l'en protègent.
	float T = Spent(S) * (1.f - S.Experience * Tuning->ExperienceVision);
	if (S.Place == EABPlace::Officer)
	{
		T *= Tuning->OfficerVision;
	}
	// Derrière un bouclier levé, on voit moins.
	if (S.bShieldUp)
	{
		T += Tuning->ShieldUpVision;
	}
	T = FMath::Clamp(T, 0.f, 1.f);
	// Portée au calme : celle de sa troupe (VisionRange) ; l'officier garde la vue large de CalmRange.
	const UABTroopData* Troop = TroopOf(S);
	const float Calm = (Tuning->bTroopVisionRange && CVarTroopVision.GetValueOnAnyThread() != 0 && Troop && S.Place != EABPlace::Officer) ? Troop->VisionRange : Tuning->CalmRange;
	OutRange = FMath::Lerp(Calm, Tuning->TenseRange, T);
	// Casque fermé, visière faussée : il voit moins loin.
	if (S.ArmorAt(EABBodyZone::Head) >= Tuning->ClosedHelmArmor && !S.ArmorRemoved[static_cast<int32>(EABBodyZone::Head)])
	{
		OutRange *= 1.f - Tuning->ClosedHelmVision;
	}
	if (S.ArmorHandicap[static_cast<int32>(EABBodyZone::Head)])
	{
		OutRange *= 1.f - Tuning->HeadHandicapVision;
	}
	OutFocus = FMath::Lerp(Tuning->CalmFocusHalfAngle, Tuning->TenseFocusHalfAngle, T);
	OutPeriphery = FMath::Max(OutFocus + 1.f, FMath::Lerp(Tuning->CalmPeripheryHalfAngle, Tuning->TensePeripheryHalfAngle, T));
}

FABSight UABBattleSubsystem::SightOf(const FABSoldier& S) const
{
	FABSight V;
	GetVision(S, V.Range, V.Focus, V.Periphery);
	// Un archer voit aussi loin qu'il faut dans la zone de tir que son officier lui a désignée.
	if (S.Place != EABPlace::Officer && Squads.IsValidIndex(S.SquadId) && IsRanged(S))
	{
		const FABSquadState& Squad = Squads[S.SquadId];
		if (Squad.ZoneUntil >= BattleTime)
		{
			V.ZoneCenter = Squad.ZoneCenter;
			V.ZoneRadius = Tuning->ArcherZoneRadius;
		}
	}
	return V;
}

void UABBattleSubsystem::GatherSight(const FABSoldier& S, const FABSight& Sight, float Radius, FABNearList& Out) const
{
	GatherNear(S.Position, Radius, Out);
	if (Sight.ZoneRadius <= 0.f)
	{
		return;
	}
	FABNearList Zone;
	GatherNear(Sight.ZoneCenter, Sight.ZoneRadius, Zone);
	if (Zone.Num() == 0)
	{
		return;
	}
	Out.Append(Zone);
	Out.Sort();
	int32 Write = 0;
	for (int32 i = 0; i < Out.Num(); ++i)
	{
		if (i == 0 || Out[i] != Out[i - 1])
		{
			Out[Write++] = Out[i];
		}
	}
	Out.SetNum(Write);
}

bool UABBattleSubsystem::CanSee(const FABSoldier& S, const FVector2D& Point, bool bWithSense) const
{
	return CanSee(S, SightOf(S), Point, bWithSense);
}

bool UABBattleSubsystem::CanSee(const FABSoldier& S, const FABSight& Sight, const FVector2D& Point, bool bWithSense, bool bLineOfSight) const
{
	const float Dist = FVector2D::Distance(S.Position, Point);
	if (bWithSense && Dist <= Tuning->SenseRadius)
	{
		return true;
	}

	// Dans la zone de tir désignée par l'officier : seul le relief compte.
	if (Sight.ZoneRadius > 0.f && FVector2D::Distance(Point, Sight.ZoneCenter) <= Sight.ZoneRadius)
	{
		return !bLineOfSight || !Terrain || Terrain->HasLineOfSight(S.Position, Point);
	}

	const float Range = Sight.Range;
	const float Focus = Sight.Focus;
	const float Periphery = Sight.Periphery;
	if (Dist > Range)
	{
		return false;
	}
	const float Angle = AngleTo(S, Point);
	if (Angle > Focus)
	{
		if (Angle > Periphery)
		{
			return false;	// dans son dos
		}
		// Vision périphérique : porte de moins en moins loin vers le dos.
		const float T = (Angle - Focus) / (Periphery - Focus);
		if (Dist > Range * FMath::Lerp(1.f, Tuning->PeripheryEdgeRange, T))
		{
			return false;
		}
	}
	// Dans le cône : encore faut-il que le relief et la forêt laissent passer le regard.
	return !bLineOfSight || !Terrain || Terrain->HasLineOfSight(S.Position, Point);
}

void UABBattleSubsystem::Perceive(FABSoldier& S)
{
	const FVector2D Forward = DirFromYaw(S.Facing);

	float Danger = 0.f;
	float NearestDist = FLT_MAX;
	int32 Nearest = INDEX_NONE;
	bool bAllyAhead = false;
	int32 Allies = 0;

	const FABSight Sight484 = SightOf(S);	// calculée une fois pour toute la boucle
	FABNearList Near484;
	GatherNear(S.Position, FMath::Max3(FMath::Max(Sight484.Range, Tuning->SenseRadius), Tuning->CrowdRadius, 200.f), Near484);
	for (const int32 NearId : Near484)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Id == S.Id || !O.IsAlive())
		{
			continue;
		}
		const float Dist = FVector2D::Distance(S.Position, O.Position);

		if (O.Team == S.Team)
		{
			if (O.IsActive() && Dist < Tuning->CrowdRadius)
			{
				++Allies;
			}
			// Un camarade juste devant moi : je ne suis pas au premier rang.
			if (O.IsActive() && Dist < 200.f && FVector2D::DotProduct((O.Position - S.Position) / FMath::Max(Dist, 1.f), Forward) > 0.7f)
			{
				bAllyAhead = true;
			}
			continue;
		}

		if (!CanSee(S, Sight484, O.Position))
		{
			continue;
		}
		// On préfère viser quelqu'un qui tient encore debout plutôt qu'un fuyard.
		const float Score = O.Act == EABSoldierAct::Flee ? Dist * 2.f : Dist;
		if (Score < NearestDist)
		{
			NearestDist = Score;
			Nearest = O.Id;
		}
		if (O.Act != EABSoldierAct::Flee)
		{
			if (Dist < Tuning->DangerRadius)
			{
				Danger += Tuning->DangerPerEnemy * (1.f - Dist / Tuning->DangerRadius);
			}
			const float Reach = FMath::Max(ReachOf(S), ReachOf(O)) + 50.f;
			if (Dist <= Reach)
			{
				Danger += Tuning->MeleeDanger;
			}
		}
	}

	// Rapport de forces local : dominant, il a moins peur ; dominé, il a plus peur (carte de chaleur).
	if (Tuning->bUseHeat && Danger > 0.f)
	{
		Danger *= FMath::Clamp(1.f / HeatBalance(S, S.Position), Tuning->HeatFearMin, Tuning->HeatFearMax);
	}
	S.bSeesEnemy = Nearest != INDEX_NONE;
	// Un voisin a crié : il se tourne vers l'ennemi que celui-ci a vu (sans le voir lui-même).
	if (Nearest == INDEX_NONE && S.AlertTimer > 0.f && Soldiers.IsValidIndex(S.AlertTargetId) && Soldiers[S.AlertTargetId].IsActive())
	{
		Nearest = S.AlertTargetId;
	}
	S.Threat = Danger;
	S.NearbyAllies = Allies;
	S.NearestSeenEnemy = Nearest;
	S.NearestSeenEnemyDist = Nearest != INDEX_NONE ? FVector2D::Distance(S.Position, Soldiers[Nearest].Position) : 0.f;
	S.bFrontRank = !bAllyAhead;
}

// =====================================================================
// Décisions
// =====================================================================

bool UABBattleSubsystem::Hears(const FABSoldier& S, const FABSquadState& Squad) const
{
	if (Squad.Shout == EABShout::None || !Soldiers.IsValidIndex(Squad.OfficerId) || S.Id == Squad.OfficerId)
	{
		return false;
	}
	const FABSoldier& Officer = Soldiers[Squad.OfficerId];
	return Officer.IsActive()
		&& S.Exhaustion < Tuning->DeafExhaustion
		&& FVector2D::Distance(S.Position, Officer.Position) <= Tuning->VoiceRange;
}

void UABBattleSubsystem::Decide(FABSoldier& S)
{
	const FABSquadState& Squad = Squads[S.SquadId];
	S.bRun = false;
	S.bBackward = false;
	S.bHasFaceYaw = false;
	S.bBraced = false;
	S.bCharging = false;

	// En fuite : vers l'arrière, jusqu'à se rallier ou quitter le terrain.
	if (S.Act == EABSoldierAct::Flee)
	{
		if (S.Exhaustion <= Tuning->RallyExhaustion && S.CalmTimer >= Tuning->RallyDelay)
		{
			S.Act = EABSoldierAct::Hold;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] Un soldat (camp %d) se rallie"), BattleTime, S.Team);
		}
		else
		{
			S.bShieldUp = false;
			S.bPosted = false;
			S.bSpearLowered = false;	// on ne fuit pas la lance couchée
			S.TargetId = INDEX_NONE;
			if (S.CalmTimer >= Tuning->RallyDelay)
			{
				// Plus de danger en vue : il s'arrête et reprend son souffle.
				S.Goal = S.Position;
				return;
			}
			S.Goal = FleePoint(S);
			S.bRun = true;
			return;
		}
	}

	// Saignement grave : il sort de la ligne pour se bander à l'écart, derrière sa troupe, puis reviendra.
	if (S.BleedRate >= Tuning->SevereBleed)
	{
		if (S.Act != EABSoldierAct::Bandage)
		{
			S.Act = EABSoldierAct::Bandage;
			S.BandageTimer = 0.f;
			S.Goal = Squad.Centroid - TeamForward[S.Team] * Tuning->BandageDistance;	// l'endroit est choisi une fois
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un blessé (camp %d) sort de la ligne pour se bander"), BattleTime, S.Team);
		}
		S.TargetId = INDEX_NONE;
		S.bShieldUp = false;
		S.bPosted = false;
		// Un ennemi tout près : il recule en lui faisant face.
		if (S.NearestSeenEnemy != INDEX_NONE && S.NearestSeenEnemyDist < 400.f)
		{
			S.bBackward = true;
			S.FaceYaw = YawFromDir(Soldiers[S.NearestSeenEnemy].Position - S.Position);
			S.bHasFaceYaw = true;
		}
		return;
	}

	S.bHearsOfficer = Hears(S, Squad);

	// Sans officier et sans ennemi en vue : confus, il se regroupe vers la zone sûre en attendant un remplaçant.
	// Au contact (ou si un voisin a crié), il continue de se battre comme les autres.
	if (S.Place == EABPlace::Fighter && Squad.ReplaceTimer >= 0.f && S.NearestSeenEnemy == INDEX_NONE)
	{
		S.TargetId = INDEX_NONE;
		S.Goal = Squad.SafePoint + (S.Position - Squad.Centroid);
		S.Act = FVector2D::Distance(S.Position, S.Goal) > 200.f ? EABSoldierAct::Advance : EABSoldierAct::Hold;
		return;
	}

	// L'officier : il reste à sa place et ne frappe que si on vient à lui.
	// S'il ne reste plus de combattants, il se bat comme les autres.
	// Un officier à cheval se tient au centre de sa troupe (il en est le cœur, pas la pointe).
	if (S.Place != EABPlace::Fighter && Squad.FightersInRanks > 0)
	{
		// À pied : dans la ligne, juste en retrait ; en carré : au milieu. À cheval : toujours au centre de la formation.
		S.Goal = (IsMounted(S) || Squad.Shout == EABShout::SpearSquare) ? Squad.Centroid : Squad.Centroid - TeamForward[S.Team] * Tuning->OfficerSetBack;
		if (IsMounted(S))
		{
			// Le centre de la box, un peu vers l'avant ; il galope pour ne pas rester en arrière quand la troupe file.
			S.Goal += Squad.FrameDir * Squad.EnvHalf.X * Tuning->MountedOfficerAhead;
			S.bRun = FVector2D::Distance(S.Position, S.Goal) > 250.f;
		}
		S.Act = EABSoldierAct::Hold;
		S.TargetId = INDEX_NONE;
		if (S.NearestSeenEnemy != INDEX_NONE)
		{
			S.FaceYaw = YawFromDir(Soldiers[S.NearestSeenEnemy].Position - S.Position);
			S.bHasFaceYaw = true;
			if (S.NearestSeenEnemyDist <= ReachOf(S) + 50.f)
			{
				S.Act = EABSoldierAct::Fight;
				S.TargetId = S.NearestSeenEnemy;
				S.Goal = S.Position;
			}
		}
		return;
	}

	if (IsMounted(S))
	{
		DecideCavalry(S, Squad);
	}
	else if (IsRanged(S))
	{
		DecideArcher(S, Squad);
	}
	else
	{
		DecideMelee(S, Squad);
	}
	// Une lance levée ne reçoit pas une charge : il faut qu'elle soit couchée.
	if (HasSpear(S) && !S.bSpearLowered)
	{
		S.bBraced = false;
	}

	// « Faites face » : ceux qui l'entendent se tournent vers la menace.
	if (S.bHearsOfficer && Squad.Shout == EABShout::FaceThreat && S.Act != EABSoldierAct::Fight)
	{
		S.FaceYaw = YawFromDir(Squad.ShoutDir);
		S.bHasFaceYaw = true;
	}

	// Boucliers : chacun lève le sien quand des flèches tombent près de lui, ou quand l'officier le crie.
	// On le baisse pour se battre ou pour courir.
	const bool bUnderArrows = S.ArrowAlertTimer > 0.f || (S.bHearsOfficer && Squad.Shout == EABShout::Shields);
	S.bShieldUp = S.Shield != EABShieldType::None && bUnderArrows && !S.bRun && S.Act != EABSoldierAct::Fight;
}

void UABBattleSubsystem::DecideMelee(FABSoldier& S, const FABSquadState& Squad)
{
	const UABTroopData* Troop = TroopOf(S);
	const FABSoldier* Enemy = Soldiers.IsValidIndex(S.NearestSeenEnemy) ? &Soldiers[S.NearestSeenEnemy] : nullptr;
	float Dist = S.NearestSeenEnemyDist;

	// Lancier : l'ennemi est sous sa pointe (moins de la moitié de l'allonge). S'il y reste trop longtemps,
	// il lâche la lance pour son arme secondaire ; un expérimenté la sort plus tôt.
	if (HasSpear(S))
	{
		const bool bUnderPoint = Enemy && Dist - 50.f < ReachOf(S) * 0.5f;
		S.TooCloseTimer = bUnderPoint ? S.TooCloseTimer + Tuning->DecisionInterval : 0.f;
		if (S.TooCloseTimer >= Tuning->SidearmDelay * (1.f - S.Experience * Tuning->SidearmExperience))
		{
			DrawSidearm(S);
		}
	}
	const bool bSpear = HasSpear(S);
	const float StrikeRange = ReachOf(S) + 50.f;

	// La troupe d'archers que sa troupe protège (lanciers déployés près d'eux), s'il en reste.
	const FABSquadState* Guarded = Squads.IsValidIndex(Squad.GuardedSquadId) && Squads[Squad.GuardedSquadId].InRanks > 0
		? &Squads[Squad.GuardedSquadId] : nullptr;
	const FVector2D GuardPoint = Guarded ? Guarded->Centroid + Squad.ThreatDir * Tuning->GuardOffset : FVector2D::ZeroVector;
	// Ce qu'un garde va repousser, dans sa laisse (GuardLeash autour de sa place) : un fantassin, ou un cavalier qui
	// fonce vers ses archers. Il revient ensuite devant eux.
	auto GuardRepels = [&](const FABSoldier& O)
	{
		if (!Guarded || FVector2D::Distance(O.Position, GuardPoint) >= Tuning->GuardLeash)
		{
			return false;
		}
		return !IsMounted(O)
			|| FVector2D::DotProduct(DirFromYaw(O.Facing), (Guarded->Centroid - O.Position).GetSafeNormal()) > 0.7f;
	};

	// Un ennemi qu'il voit charger vers lui ou sa troupe. Un lancier réagit aussi à un cavalier qui arrive au galop.
	const FABSoldier* Charger = nullptr;
	float ChargerDist = FLT_MAX;
	const FABSight Sight707 = SightOf(S);	// calculée une fois pour toute la boucle
	FABNearList Near707;
	GatherNear(S.Position, FMath::Max(Tuning->SpearBraceDistance, Tuning->ChargeDistance), Near707);
	for (const int32 NearId : Near707)
	{
		const FABSoldier& O = Soldiers[NearId];
		const bool bRider = bSpear && IsMounted(O) && O.bRun;
		if (O.Team == S.Team || !(O.bCharging || bRider) || !O.IsActive())
		{
			continue;
		}
		const float D = FVector2D::Distance(S.Position, O.Position);
		const FVector2D Heading = DirFromYaw(O.Facing);
		const bool bTowardUs = FVector2D::DotProduct(Heading, (Squad.Centroid - O.Position).GetSafeNormal()) > 0.7f
			|| FVector2D::DotProduct(Heading, (S.Position - O.Position).GetSafeNormal()) > 0.7f;
		const float Limit = bRider ? FMath::Max(Tuning->SpearBraceDistance, Tuning->ChargeDistance) : Tuning->ChargeDistance;
		if (D < Limit && D < ChargerDist && bTowardUs && CanSee(S, Sight707, O.Position))
		{
			Charger = &O;
			ChargerDist = D;
		}
	}

	// Lance couchée ou levée : couchée sur l'ordre « Piques en ligne ! » ou « Formez le carré ! », face à une charge,
	// ou quand un ennemi est tout près ; levée sinon, pour marcher à son aise. Un cavalier tout près ne compte que s'il
	// vient vers lui (pas un cavalier qui passe à côté).
	const bool bSpearFormation = S.bHearsOfficer && (Squad.Shout == EABShout::SpearLine || Squad.Shout == EABShout::SpearSquare);
	if (bSpear)
	{
		bool bCloseThreat = Enemy && Dist < Tuning->SpearLowerDistance;
		if (bCloseThreat && IsMounted(*Enemy))
		{
			bCloseThreat = FVector2D::DotProduct(DirFromYaw(Enemy->Facing), (S.Position - Enemy->Position).GetSafeNormal()) > 0.7f;
		}
		SetSpearLowered(S, bSpearFormation || Charger != nullptr || bCloseThreat);
	}

	// À bout au contact, ou face à une charge : il recule en faisant face.
	if (Charger && S.Exhaustion > Tuning->FallBackExhaustion)
	{
		Enemy = Charger;
		Dist = ChargerDist;
	}
	if (Enemy && S.Exhaustion > Tuning->FallBackExhaustion && (Dist < StrikeRange * 2.f || Enemy == Charger))
	{
		S.Act = EABSoldierAct::FallBack;
		S.bBackward = true;
		S.Goal = S.Position + (S.Position - Enemy->Position).GetSafeNormal() * 300.f;
		S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
		S.bHasFaceYaw = true;
		S.TargetId = Enemy->Id;
		return;
	}

	// « Reculez ! » : recul en ordre, face à l'ennemi.
	if (S.bHearsOfficer && Squad.Shout == EABShout::FallBack)
	{
		S.Act = EABSoldierAct::FallBack;
		S.bBackward = true;
		S.Goal = Squad.ShoutPoint + (S.Position - Squad.Centroid);
		if (Enemy)
		{
			S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
			S.bHasFaceYaw = true;
			S.TargetId = Enemy->Id;
		}
		return;
	}

	// Sans bouclier sous les flèches, et rien qui le menace de près ni d'ordre de formation : il tente de se mettre à
	// l'abri derrière l'allié à bouclier le plus proche, du côté opposé aux tireurs, sans trop s'éloigner de sa troupe.
	if (S.Shield == EABShieldType::None && S.ArrowAlertTimer > 0.f && !bSpearFormation && !Charger
		&& !(Enemy && Dist < Tuning->SpearLowerDistance))
	{
		const FABSoldier* Shooter = nullptr;
		const FABSoldier* Cover = nullptr;
		float ShooterDist = FLT_MAX;
		float CoverDist = Tuning->CoverSearchDistance;
		// (Pas de grille ici : le tireur le plus proche peut être n'importe où.)
		for (const FABSoldier& O : Soldiers)
		{
			if (!O.IsActive())
			{
				continue;
			}
			const float D = FVector2D::Distance(S.Position, O.Position);
			if (O.Team != S.Team && IsRanged(O) && D < ShooterDist)
			{
				ShooterDist = D;
				Shooter = &O;
			}
			else if (O.Team == S.Team && O.Id != S.Id && O.Shield != EABShieldType::None && !IsMounted(O) && D < CoverDist)
			{
				CoverDist = D;
				Cover = &O;
			}
		}
		if (Shooter && Cover)
		{
			const FVector2D Spot = Cover->Position + (Cover->Position - Shooter->Position).GetSafeNormal() * Tuning->CoverOffset;
			if (FVector2D::Distance(Spot, Squad.Centroid) < Tuning->CoverLeash)
			{
				S.Act = EABSoldierAct::Advance;
				S.TargetId = INDEX_NONE;
				S.Goal = Spot;
				return;
			}
		}
	}

	// « Formez le carré ! » : chacun prend le côté du carré le plus proche de lui, lance couchée vers l'extérieur.
	// On ne poursuit personne, on frappe ce qui vient à portée.
	if (S.bHearsOfficer && Squad.Shout == EABShout::SpearSquare)
	{
		// Le périmètre (8 demi-côtés) accueille tous les combattants à leur espacement.
		float Half = FMath::Max(Troop->Spacing * FMath::Max(Squad.FightersInRanks, 1) / 8.f, 100.f);
		// Gardes d'archers : le carré est centré sur les archers et assez grand pour les contenir.
		FVector2D SquareCenter = Squad.Centroid;
		if (Squads.IsValidIndex(Squad.GuardedSquadId) && Squads[Squad.GuardedSquadId].InRanks > 0)
		{
			const FABSquadState& Archers = Squads[Squad.GuardedSquadId];
			SquareCenter = Archers.Centroid;
			Half = FMath::Max(Half, FMath::Max(Archers.EnvHalf.X, Archers.EnvHalf.Y) + Tuning->SquareArcherMargin);
		}
		const FVector2D Front = Squad.ShoutDir.IsNearlyZero() ? TeamForward[S.Team] : Squad.ShoutDir;
		const FVector2D Side(-Front.Y, Front.X);
		FVector2D Local = S.Position - SquareCenter;
		if (Local.SizeSquared() < 1.f)
		{
			Local = DirFromYaw(S.Id * 137.5f);
		}
		const float F = FVector2D::DotProduct(Local, Front);
		const float L = FVector2D::DotProduct(Local, Side);
		FVector2D Out;
		FVector2D Slot;
		if (FMath::Abs(F) >= FMath::Abs(L))
		{
			Out = Front * FMath::Sign(F);
			Slot = Out * Half + Side * FMath::Clamp(L, -Half, Half);
		}
		else
		{
			Out = Side * FMath::Sign(L);
			Slot = Out * Half + Front * FMath::Clamp(F, -Half, Half);
		}
		S.Act = EABSoldierAct::Hold;
		S.Goal = SquareCenter + Slot;
		S.bBraced = bSpear;
		const bool bInReach = Enemy && Dist <= StrikeRange;
		S.TargetId = bInReach ? Enemy->Id : INDEX_NONE;
		if (bInReach)
		{
			S.Act = EABSoldierAct::Fight;
		}
		S.FaceYaw = YawFromDir(Out);	// sa pointe reste tournée vers l'extérieur de son côté
		S.bHasFaceYaw = true;
		return;
	}

	// « Piques en ligne ! » : toutes les lances couchées vers la menace. La ligne ne s'arrête pas : elle marche,
	// lentement (lances couchées), sur l'infanterie devant elle ou vers la cible viable la plus proche ; les gardes,
	// eux, suivent leurs archers. Elle frappe ce qui vient à portée.
	if (S.bHearsOfficer && Squad.Shout == EABShout::SpearLine)
	{
		// Les gardes pointent vers la menace qui pèse sur leurs archers (ils se tiennent entre elle et eux).
		const FVector2D Dir = Guarded ? Squad.ThreatDir : Squad.ShoutDir;
		const FVector2D Front = Dir.IsNearlyZero() ? TeamForward[S.Team] : Dir;
		S.bHasFaceYaw = true;
		S.FaceYaw = YawFromDir(Front);
		if (Enemy && Dist <= StrikeRange)
		{
			S.Act = EABSoldierAct::Fight;
			S.TargetId = Enemy->Id;
			S.Goal = S.Position;
			S.bBraced = bSpear;
			return;
		}
		const bool bAhead = Enemy && FVector2D::DotProduct((Enemy->Position - S.Position).GetSafeNormal(), Front) > 0.7f;
		// Les gardes, eux, vont repousser ce qui menace leurs archers dans leur laisse, puis reviennent.
		if (Guarded && Enemy && GuardRepels(*Enemy))
		{
			S.Act = EABSoldierAct::Engage;
			S.TargetId = Enemy->Id;
			S.Goal = Enemy->Position;
			return;
		}
		if (!Guarded && Enemy && !IsMounted(*Enemy) && bAhead && Dist < Tuning->EngageDistance)
		{
			S.Act = EABSoldierAct::Engage;
			S.TargetId = Enemy->Id;
			S.Goal = Enemy->Position;
			return;
		}
		S.TargetId = INDEX_NONE;
		S.Goal = Guarded ? GuardPoint + (S.Position - Squad.Centroid) : SteerAround(S, ViableGoal(S));
		S.Act = !Guarded || FVector2D::Distance(S.Position, S.Goal) > 200.f ? EABSoldierAct::Advance : EABSoldierAct::Hold;
		S.bBraced = bSpear;
		return;
	}

	if (Enemy && Dist <= StrikeRange)
	{
		S.Act = EABSoldierAct::Fight;
		S.bBraced = Charger != nullptr;	// reçoit la charge de pied ferme
		S.TargetId = Enemy->Id;
		if (bSpear)
		{
			// À longueur de lance : il s'arrête là au lieu de coller, et recule d'un pas si l'ennemi s'approche
			// et qu'il a la place derrière lui.
			const FVector2D Away = (S.Position - Enemy->Position).GetSafeNormal();
			const float Keep = ReachOf(S) * Tuning->SpearKeepDistance + 50.f;
			S.Goal = Enemy->Position + Away * Keep;
			if (Dist < Keep)
			{
				bool bRoom = true;
				const FVector2D Behind = S.Position + Away * 100.f;
				FABNearList Near910;
				GatherNear(Behind, Tuning->PersonalSpace, Near910);
				for (const int32 NearId : Near910)
				{
					const FABSoldier& O = Soldiers[NearId];
					if (O.Id != S.Id && O.IsAlive() && FVector2D::Distance(O.Position, Behind) < Tuning->PersonalSpace)
					{
						bRoom = false;
						break;
					}
				}
				if (bRoom)
				{
					S.bBackward = true;
				}
				else
				{
					S.Goal = S.Position;
				}
			}
		}
		else
		{
			S.Goal = Enemy->Position;	// il colle à son adversaire
		}
		S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
		S.bHasFaceYaw = true;
		return;
	}

	// Face à une charge, sans attendre d'ordre : selon son épuisement.
	if (Charger)
	{
		// Face à des chevaux, un fantassin ne contre-charge pas et ne plie pas pour les prendre de flanc :
		// il tient sa place dans le bloc, face à eux (le lancier plante sa lance).
		if (IsMounted(*Charger))
		{
			S.Act = EABSoldierAct::Hold;
			S.TargetId = Charger->Id;
			S.Goal = S.Position;
			S.bBraced = true;
			S.FaceYaw = YawFromDir(Charger->Position - S.Position);
			S.bHasFaceYaw = true;
			return;
		}

		const FVector2D Forward = TeamForward[S.Team];
		const FVector2D Right(-Forward.Y, Forward.X);
		const float Lateral = FVector2D::DotProduct(S.Position - Squad.Centroid, Right);
		const float HalfWidth = FMath::Max(Troop->Files - 1, 1) * Troop->Spacing * 0.5f;
		const bool bWing = FMath::Abs(Lateral) >= HalfWidth * Tuning->WingFraction;

		// En bout de ligne, s'il a la place : il plie pour prendre le chargeur de flanc.
		if (bWing && Charger->TargetId != S.Id)
		{
			const FVector2D FlankGoal = Charger->Position + Right * FMath::Sign(Lateral) * Tuning->FlankOffset;
			bool bRoom = true;
			FABNearList Near964;
			GatherNear(S.Position, Tuning->LocalRadius + static_cast<float>(FVector2D::Distance(S.Position, FlankGoal)), Near964);
			for (const int32 NearId : Near964)
			{
				const FABSoldier& O = Soldiers[NearId];
				// Les chargeurs eux-mêmes ne comptent pas : c'est eux qu'on veut prendre de flanc.
				if (O.Team != S.Team && O.IsActive() && !O.bCharging
					&& (FVector2D::Distance(O.Position, S.Position) < Tuning->LocalRadius
						|| FVector2D::Distance(O.Position, FlankGoal) < Tuning->LocalRadius))
				{
					bRoom = false;
					break;
				}
			}
			if (bRoom)
			{
				S.Act = EABSoldierAct::Engage;
				S.TargetId = Charger->Id;
				S.Goal = FlankGoal;
				S.FaceYaw = YawFromDir(Charger->Position - S.Position);
				S.bHasFaceYaw = true;
				return;
			}
		}

		// Encore frais : il contre-charge.
		if (S.Exhaustion < Tuning->CounterChargeExhaustion && ChargeIsWorth(S, Charger->Position))
		{
			S.Act = EABSoldierAct::Engage;
			S.TargetId = Charger->Id;
			S.Goal = Charger->Position;
			S.bRun = true;
			S.bCharging = true;
			return;
		}

		// Sinon il tient la ligne et reçoit la charge de pied ferme.
		S.Act = EABSoldierAct::Hold;
		S.TargetId = Charger->Id;
		S.Goal = S.Position;
		S.bBraced = true;
		S.FaceYaw = YawFromDir(Charger->Position - S.Position);
		S.bHasFaceYaw = true;
		return;
	}

	// L'infanterie à pied ne poursuit jamais un cavalier : elle ne le frappe que s'il vient à portée (plus haut).
	// Elle va plutôt au contact des fantassins qu'elle voit ; s'il n'y en a pas, elle reste en bloc, face aux cavaliers.
	// Exception : un garde va au-devant d'un cavalier qui fonce vers ses archers, dans sa laisse.
	const FABSoldier* WatchedRider = nullptr;
	if (Enemy && IsMounted(*Enemy) && !GuardRepels(*Enemy))
	{
		WatchedRider = Enemy;
		Enemy = nullptr;
		Dist = FLT_MAX;
		const FABSight Sight1016 = SightOf(S);	// calculée une fois pour toute la boucle
		FABNearList Near1016;
		GatherNear(S.Position, Tuning->EngageDistance, Near1016);
		for (const int32 NearId : Near1016)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team == S.Team || !O.IsActive() || IsMounted(O))
			{
				continue;
			}
			const float D = FVector2D::Distance(S.Position, O.Position);
			if (D < Dist && D < Tuning->EngageDistance && CanSee(S, Sight1016, O.Position))
			{
				Dist = D;
				Enemy = &O;
			}
		}
	}
	// « Serrez les rangs ! » avec des cavaliers en vue et personne à pied à combattre : le bloc se resserre et continue
	// d'avancer vers une cible viable, plus lentement (TightenSpeed), en faisant front aux cavaliers sans les poursuivre.
	if (!Enemy && WatchedRider && S.bHearsOfficer && Squad.Shout == EABShout::Tighten && !Guarded)
	{
		S.Act = EABSoldierAct::Advance;
		S.TargetId = INDEX_NONE;
		S.Goal = SteerAround(S, ViableGoal(S));
		S.FaceYaw = YawFromDir(WatchedRider->Position - S.Position);
		S.bHasFaceYaw = true;
		return;
	}

	const bool bHold = S.bHearsOfficer && Squad.Shout == EABShout::Hold;
	bool bPursuable = Enemy && (Enemy->Act != EABSoldierAct::Flee || Dist < Tuning->EngageDistance * 0.3f);
	// Les gardes des archers ne s'éloignent pas : ils ne vont au contact que près de l'endroit qu'ils tiennent.
	if (Guarded && Enemy)
	{
		bPursuable &= FVector2D::Distance(Enemy->Position, GuardPoint) < Tuning->GuardLeash;
	}
	if (Enemy && bPursuable && Dist < Tuning->EngageDistance && (!bHold || Guarded))
	{
		// Va au contact au pas ; ne court (charge) que si l'officier crie « Chargez ! » (jamais les gardes).
		S.Act = EABSoldierAct::Engage;
		S.TargetId = Enemy->Id;
		S.Goal = Enemy->Position;
		S.bCharging = !Guarded && S.bHearsOfficer && Squad.Shout == EABShout::Charge && Dist < Tuning->ChargeDistance
				&& ChargeIsWorth(S, Enemy->Position);
		S.bRun = S.bCharging;
		return;
	}

	S.TargetId = INDEX_NONE;
	if (Guarded)
	{
		// Il tient sa place entre les archers et la menace, avec ses camarades.
		S.Goal = GuardPoint + (S.Position - Squad.Centroid);
		S.Act = FVector2D::Distance(S.Position, S.Goal) > 200.f ? EABSoldierAct::Advance : EABSoldierAct::Hold;
		S.FaceYaw = YawFromDir(Squad.ThreatDir);
		S.bHasFaceYaw = true;
	}
	else if (bHold)
	{
		// « Tenez ! » : il tient sa place dans la formation ; s'il en est trop loin, il y revient.
		S.Goal = StayInFormation(S, S.Position);
		S.Act = FVector2D::Distance(S.Position, S.Goal) > 100.f ? EABSoldierAct::Advance : EABSoldierAct::Hold;
	}
	else
	{
		// Comportement de base de l'homme d'armes : il ne s'arrête jamais, il marche vers la cible viable la plus proche
		// (de l'infanterie qu'il voit, sinon la troupe ennemie à pied la plus proche, sinon la zone ennemie).
		S.Act = EABSoldierAct::Advance;
		S.Goal = SteerAround(S, ViableGoal(S));
	}
	if (Enemy)
	{
		S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
		S.bHasFaceYaw = true;
	}
	else if (WatchedRider)
	{
		S.FaceYaw = YawFromDir(WatchedRider->Position - S.Position);
		S.bHasFaceYaw = true;
	}
}

FVector2D UABBattleSubsystem::ViableGoal(const FABSoldier& S) const
{
	// 1. L'ennemi à pied le plus proche qu'il voit (on ne court pas après des cavaliers).
	const FABSoldier* Best = nullptr;
	float BestDist = FLT_MAX;
	const FABSight Sight1098 = SightOf(S);	// calculée une fois pour toute la boucle
	FABNearList Near1098;
	GatherNear(S.Position, FMath::Max(Sight1098.Range, Tuning->SenseRadius), Near1098);
	for (const int32 NearId : Near1098)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team == S.Team || !O.IsActive() || IsMounted(O))
		{
			continue;
		}
		const float D = FVector2D::Distance(S.Position, O.Position);
		if (D < BestDist && CanSee(S, Sight1098, O.Position))
		{
			BestDist = D;
			Best = &O;
		}
	}
	if (Best)
	{
		return Best->Position;
	}
	// 2. Sinon l'objectif que son officier a choisi pour la troupe (revu toutes les ObjectiveInterval secondes).
	const FABSquadState& Own = Squads[S.SquadId];
	if (Own.bHasObjective && S.Place != EABPlace::Officer)
	{
		return Own.Objective;
	}
	return SquadObjective(Own);
}

FVector2D UABBattleSubsystem::SquadObjective(const FABSquadState& Squad) const
{
	// La troupe ennemie la plus proche, à pied de préférence (l'armée sait à peu près où est l'ennemi), sinon la zone ennemie.
	const FABSquadState* BestSquad = nullptr;
	float BestSquadScore = FLT_MAX;
	for (const FABSquadState& Other : Squads)
	{
		if (Other.Team == Squad.Team || Other.InRanks <= 0 || !Other.Troop)
		{
			continue;
		}
		const float Score = FVector2D::Distance(Squad.Centroid, Other.Centroid) * (Other.Troop->bMounted ? 3.f : 1.f);
		if (Score < BestSquadScore)
		{
			BestSquadScore = Score;
			BestSquad = &Other;
		}
	}
	return BestSquad ? BestSquad->Centroid : TeamHome[1 - Squad.Team];
}

FVector2D UABBattleSubsystem::SafePointFor(const FABSquadState& Squad) const
{
	// Le point le plus sûr autour de la troupe d'après la carte de chaleur : beaucoup d'alliés, peu d'ennemis, pas trop loin.
	const int32 Enemy = 1 - (Squad.Team & 1);
	FVector2D Best = Squad.Centroid;
	float BestCost = FLT_MAX;
	for (const float Radius : { 0.f, 1500.f, 3000.f, 5000.f })
	{
		const int32 Steps = Radius > 0.f ? 12 : 1;
		for (int32 k = 0; k < Steps; ++k)
		{
			const float Angle = 2.f * PI * k / Steps;
			const FVector2D P = Squad.Centroid + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
			const float Cost = (HeatAt(P, Enemy) + 0.1f) / (HeatAt(P, Squad.Team) + 0.1f) + Radius * 0.0001f;
			if (Cost < BestCost)
			{
				BestCost = Cost;
				Best = P;
			}
		}
	}
	return Best;
}

void UABBattleSubsystem::UpdateLeadership(float Dt)
{
	for (FABSquadState& Squad : Squads)
	{
		if (!Squad.Troop || Squad.InRanks <= 0)
		{
			continue;
		}
		// La correction de tir s'estompe : elle ne vaut que pour la cible du moment.
		const float Fade = FMath::Max(1.f - Tuning->AimBiasDecay * Dt, 0.f);
		Squad.RangeBias *= Fade;
		Squad.YawBias *= Fade;
		const bool bHasOfficer = Soldiers.IsValidIndex(Squad.OfficerId) && Soldiers[Squad.OfficerId].IsAlive();
		if (bHasOfficer)
		{
			Squad.ReplaceTimer = -1.f;
			Squad.ObjectiveTimer -= Dt;
			if (Squad.ObjectiveTimer <= 0.f)
			{
				Squad.ObjectiveTimer = Tuning->ObjectiveInterval;
				Squad.Objective = SquadObjective(Squad);
				Squad.bHasObjective = true;
			}
			continue;
		}

		// Officier tombé : le plus expérimenté des hommes encore debout prendra le relais (à égalité, le plus petit Id).
		int32 Best = INDEX_NONE;
		for (const int32 Id : Squad.Members)
		{
			const FABSoldier& M = Soldiers[Id];
			if (M.IsActive() && M.Place == EABPlace::Fighter && (Best == INDEX_NONE || M.Experience > Soldiers[Best].Experience))
			{
				Best = Id;
			}
		}
		if (Best == INDEX_NONE)
		{
			continue;
		}
		Squad.Shout = EABShout::None;
		if (Squad.ReplaceTimer < 0.f)
		{
			// Début de la confusion : plus il est expérimenté, plus elle est courte ; l'épuisement l'allonge.
			const float Delay = FMath::Lerp(Tuning->ConfusionMax, Tuning->ConfusionMin, Soldiers[Best].Experience)
				* (1.f + Squad.AverageExhaustion / 100.f * Tuning->ConfusionExhaustion);
			Squad.ReplaceTimer = Delay;
			Squad.SafeTimer = 0.f;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] La troupe %d (camp %d) a perdu son officier : confusion pendant %.1f s"), BattleTime, Squad.Id, Squad.Team, Delay);
		}
		Squad.SafeTimer -= Dt;
		if (Squad.SafeTimer <= 0.f)
		{
			Squad.SafeTimer = Tuning->SafeInterval;
			Squad.SafePoint = SafePointFor(Squad);
		}
		Squad.ReplaceTimer -= Dt;
		if (Squad.ReplaceTimer <= 0.f)
		{
			Soldiers[Best].Place = EABPlace::Officer;
			Squad.OfficerId = Best;
			Squad.ReplaceTimer = -1.f;
			Squad.ObjectiveTimer = 0.f;
			Squad.ShoutTimer = 0.f;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] La troupe %d (camp %d) a un nouvel officier"), BattleTime, Squad.Id, Squad.Team);
		}
	}
}

void UABBattleSubsystem::DecideArcher(FABSoldier& S, const FABSquadState& Squad)
{
	double ArcherMark = FPlatformTime::Seconds();
	auto ArcherLap = [this, &ArcherMark](int32 Bucket)
	{
		const double Now = FPlatformTime::Seconds();
		ArcherAcc[Bucket] += Now - ArcherMark;
		ArcherMark = Now;
	};
	const UABTroopData* Troop = TroopOf(S);

	// Au centre d'un carré de piquiers : il ne s'enfuit pas, il tire de là (les piquiers tiennent les cavaliers dehors).
	bool bProtected = false;
	for (const FABSquadState& Guard : Squads)
	{
		if (Guard.Team == S.Team && Guard.GuardedSquadId == S.SquadId && Guard.InRanks > 0 && Guard.Shout == EABShout::SpearSquare)
		{
			bProtected = true;
			break;
		}
	}

	// Un fantassin ennemi trop près : se bat s'il est encore frais, sinon s'écarte.
	const FABSoldier* Threat = nullptr;
	float ThreatDist = FLT_MAX;
	const FABSight Sight1142 = SightOf(S);	// calculée une fois pour toute la boucle
	FABNearList Near1142;
	GatherNear(S.Position, Tuning->ArcherPersonalDanger, Near1142);
	float Threats = 0.f;	// fantassins ennemis proches qu'il voit
	float Allies = 1.f;		// lui-même, plus les amis proches (un archer compte moitié moins qu'un fantassin)
	for (const int32 NearId : Near1142)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Id == S.Id || !O.IsActive())
		{
			continue;
		}
		const float D = FVector2D::Distance(S.Position, O.Position);
		if (D >= Tuning->ArcherPersonalDanger)
		{
			continue;
		}
		if (O.Team == S.Team)
		{
			Allies += IsRanged(O) ? 0.5f : 1.f;
			continue;
		}
		if (IsRanged(O) || !CanSee(S, Sight1142, O.Position))
		{
			continue;
		}
		Threats += 1.f;
		if (D < ThreatDist)
		{
			Threat = &O;
			ThreatDist = D;
		}
	}
	// Résistance : face à un danger faible (les siens font le poids) il reste à son poste ; face à un grand surnombre il
	// tient encore jusqu'à ce que l'ennemi soit tout près (ArcherFleeDistance), puis se bat tant qu'il n'est pas à bout.
	if (Threat && ThreatDist > ReachOf(S) + 50.f && bProtected)
	{
		Threat = nullptr;
	}
	else if (Threat && ThreatDist > ReachOf(S) + 50.f
		&& (Threats <= Allies * Tuning->ArcherStandOdds || ThreatDist > Tuning->ArcherFleeDistance)
		&& S.Exhaustion < Tuning->ArcherStandExhaustion)
	{
		Threat = nullptr;
	}
	if (Threat)
	{
		if (ThreatDist <= ReachOf(S) + 50.f && S.Exhaustion < Tuning->ArcherStandExhaustion)
		{
			S.Act = EABSoldierAct::Fight;
			S.TargetId = Threat->Id;
			S.Goal = S.Position;
			S.FaceYaw = YawFromDir(Threat->Position - S.Position);
			S.bHasFaceYaw = true;
			return;
		}
		S.Act = EABSoldierAct::FallBack;
		S.bPosted = false;
		S.TargetId = INDEX_NONE;
		S.Goal = S.Position + (S.Position - Threat->Position).GetSafeNormal() * 800.f;
		S.bRun = true;
		return;
	}

	ArcherLap(0);
	// « Reculez ! » : l'officier a vu l'infanterie ennemie approcher.
	if (!bProtected && S.bHearsOfficer && Squad.Shout == EABShout::FallBack)
	{
		S.Act = EABSoldierAct::FallBack;
		S.bPosted = false;
		S.TargetId = INDEX_NONE;
		S.Goal = Squad.ShoutPoint + (S.Position - Squad.Centroid);
		S.bRun = true;
		return;
	}

	// Cible : celle que désigne l'officier s'il l'entend, sinon le plus proche qu'il voit à portée. Plus d'estimation par
	// trajectoires simulées : le premier tir suit la table d'angles, puis sa troupe corrige d'après où retombent les flèches
	// (voir ProjectileImpact). Un archer posté sur sa cible la garde ; il refait le tour des cibles une décision sur huit.
	const bool bRepick = (++S.ReaimCounter % 8) == 1;
	const FABSight Sight1203 = SightOf(S);	// calculée une fois pour toute la boucle
	int32 Target = INDEX_NONE;
	const FABSoldier* Kept = (!bRepick && S.bPosted && Soldiers.IsValidIndex(S.TargetId)) ? &Soldiers[S.TargetId] : nullptr;
	if (Kept && Kept->IsAlive() && Kept->Team != S.Team && CanSee(S, Sight1203, Kept->Position))
	{
		Target = Kept->Id;
	}
	else
	{
		if (S.bHearsOfficer && Squad.Shout == EABShout::Shoot && Soldiers.IsValidIndex(Squad.ShoutTargetId)
			&& Soldiers[Squad.ShoutTargetId].IsAlive() && CanSee(S, Sight1203, Soldiers[Squad.ShoutTargetId].Position))
		{
			Target = Squad.ShoutTargetId;
		}
		else
		{
			// Le plus proche qu'il voit (cône et portée d'abord ; la ligne de vue seulement pour les premiers), sans test de tir ami.
			TArray<TPair<float, int32>, TInlineAllocator<32>> Seen;
			FABNearList Near1203;
			GatherSight(S, Sight1203, FMath::Max(Sight1203.Range, Tuning->SenseRadius), Near1203);
			for (const int32 NearId : Near1203)
			{
				const FABSoldier& O = Soldiers[NearId];
				if (O.Team != S.Team && O.IsAlive() && CanSee(S, Sight1203, O.Position, true, false))
				{
					Seen.Emplace(FVector2D::Distance(S.Position, O.Position), O.Id);
				}
			}
			// À distance égale, le plus petit Id d'abord (résultat toujours le même).
			Seen.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key || (A.Key == B.Key && A.Value < B.Value); });
			for (int32 i = 0; i < Seen.Num() && i < Tuning->ArcherCandidates; ++i)
			{
				if (CanSee(S, Sight1203, Soldiers[Seen[i].Value].Position))
				{
					Target = Seen[i].Value;
					break;
				}
			}
		}
	}
	ArcherLap(1);
	// Sa confiance : la réussite récente de sa troupe, ou rien s'il est hors de portée (il se rapprochera).
	float BestChance = -1.f;
	if (Target != INDEX_NONE)
	{
		BestChance = FVector2D::Distance(S.Position, Soldiers[Target].Position) <= Troop->Range ? Squad.HitRate : 0.f;
	}

	ArcherLap(2);
	if (Target != INDEX_NONE)
	{
		const FABSoldier& T = Soldiers[Target];
		S.TargetId = Target;
		S.FaceYaw = YawFromDir(T.Position - S.Position);
		S.bHasFaceYaw = true;

		// Ses chances de toucher d'ici. Assez bonnes : il reste et tire. Sinon il se déplace vers la cible
		// la plus alléchante, sans tirer (le tir se fait à l'arrêt), pour améliorer ses chances.
		// Chaque flèche ratée d'affilée le rend plus exigeant : posté, il finit par lever le camp pour se rapprocher.
		S.HitEstimate = BestChance;
		const float Required = FMath::Min(Tuning->ShootThreshold + S.MissStreak * Tuning->MissDoubt, 0.9f);
		if (S.bPosted && S.HitEstimate < Required)
		{
			S.bPosted = false;
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un archer (camp %d) rate trop (%d d'affilée) et se rapproche"), BattleTime, S.Team, S.MissStreak);
		}
		if (S.bPosted || bProtected || S.HitEstimate >= Required)
		{
			S.Act = EABSoldierAct::Shoot;
			S.bPosted = true;	// il a trouvé sa place : il n'en bouge plus
			S.Goal = S.Position;
			return;
		}
		// Sinon il se rapproche au plus vite, sans tirer : il s'arrêtera pour ça.
		S.Act = EABSoldierAct::Advance;
		S.Goal = S.Position + (T.Position - S.Position).GetSafeNormal() * 1000.f;
		return;
	}

	// Rien à tirer : il ne reste pas planté là. Il quitte sa place de tir et marche avec sa troupe vers la cible
	// viable la plus proche, jusqu'à en voir une (il s'arrêtera alors pour tirer).
	if (bProtected)
	{
		S.Act = EABSoldierAct::Hold;	// le carré les abrite : ils attendent sur place
		S.TargetId = INDEX_NONE;
		S.Goal = S.Position;
		return;
	}
	S.Act = EABSoldierAct::Advance;
	S.bPosted = false;
	S.TargetId = INDEX_NONE;
	S.Goal = SteerAround(S, ViableGoal(S) + (S.Position - Squad.Centroid));
	if (Soldiers.IsValidIndex(S.NearestSeenEnemy))
	{
		S.FaceYaw = YawFromDir(Soldiers[S.NearestSeenEnemy].Position - S.Position);
		S.bHasFaceYaw = true;
	}
}

void UABBattleSubsystem::DecideCavalry(FABSoldier& S, const FABSquadState& Squad)
{
	const float StrikeRange = ReachOf(S) + 50.f;
	S.RefuseTimer = FMath::Max(0.f, S.RefuseTimer - Tuning->DecisionInterval);
	S.DisengageTimer = FMath::Max(0.f, S.DisengageTimer - Tuning->DecisionInterval);
	if (S.RefuseTimer <= 0.f)
	{
		S.RefusedSquadId = INDEX_NONE;
	}

	// Dégager : s'éloigner au galop de From, jusqu'à un point où se reformer, puis repartir.
	auto Disengage = [this, &S](const FVector2D& From)
	{
		FVector2D Away = (S.Position - From).GetSafeNormal();
		if (Away.IsNearlyZero())
		{
			Away = -TeamForward[S.Team];
		}
		// Il garde son élan : il s'éloigne en biais, du côté vers lequel il galope déjà, et décrit une courbe.
		const FVector2D Heading = DirFromYaw(S.Facing);
		const float Side = (Heading.X * Away.Y - Heading.Y * Away.X) >= 0.f ? -1.f : 1.f;
		const float Bend = FMath::DegreesToRadians(Tuning->DisengageBend) * Side;
		const FVector2D Bent(Away.X * FMath::Cos(Bend) - Away.Y * FMath::Sin(Bend), Away.X * FMath::Sin(Bend) + Away.Y * FMath::Cos(Bend));
		S.RegroupPoint = From + Bent * Tuning->DisengageDistance;
		S.DisengageTimer = Tuning->DisengageTime;
		S.bChargeLanded = false;
	};

	// En route, il se faufile entre les lanciers : large écart devant une lance couchée tournée vers lui,
	// simple distance de sécurité avec les autres (lance levée, ou vus de flanc ou de dos).
	auto SteerClear = [this, &S](int32 IgnoreId)
	{
		const FVector2D ToGoal = S.Goal - S.Position;
		const float GoalDist = ToGoal.Size();
		if (GoalDist < 1.f)
		{
			return;
		}
		FVector2D Push = FVector2D::ZeroVector;
		FABNearList Near1316;
		GatherNear(S.Position, FMath::Max(Tuning->SpearAvoidDistance, Tuning->SpearSafeDistance), Near1316);
		for (const int32 NearId : Near1316)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team == S.Team || O.Id == IgnoreId || !O.IsActive() || !HasSpear(O))
			{
				continue;
			}
			const FVector2D Away = S.Position - O.Position;
			const float D = Away.Size();
			const float Keep = O.bSpearLowered && IsInFront(O, S.Position) ? Tuning->SpearAvoidDistance : Tuning->SpearSafeDistance;
			if (D < Keep && D > 1.f)
			{
				Push += Away / D * (1.f - D / Keep);
			}
		}
		if (!Push.IsNearlyZero())
		{
			const FVector2D Dir = (ToGoal / GoalDist + Push * 2.f).GetSafeNormal();
			S.Goal = S.Position + Dir * FMath::Min(GoalDist, 1000.f);
		}
	};

	const FABSoldier* Nearest = Soldiers.IsValidIndex(S.NearestSeenEnemy) ? &Soldiers[S.NearestSeenEnemy] : nullptr;

	// À bout au contact : il dégage au galop.
	if (Nearest && S.DisengageTimer <= 0.f && S.Exhaustion > Tuning->FallBackExhaustion && S.NearestSeenEnemyDist < StrikeRange * 2.f)
	{
		Disengage(Nearest->Position);
	}

	// Des fantassins frais lui foncent dessus (ils le regardent et marchent sur lui ou se battent) : il n'attend pas le choc.
	// Seule exception : il est au contact d'archers ou de fuyards qu'il est en train de sabrer et ils sont encore loin.
	if (S.DisengageTimer <= 0.f)
	{
		FVector2D ThreatCenter = FVector2D::ZeroVector;
		int32 ThreatCount = 0;
		float ClosestThreat = FLT_MAX;
		const FABSight Sight1352 = SightOf(S);	// calculée une fois pour toute la boucle
		FABNearList Near1352;
		GatherNear(S.Position, Tuning->CavalryFootThreatRadius, Near1352);
		for (const int32 NearId : Near1352)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team == S.Team || !O.IsActive() || IsMounted(O) || IsRanged(O)
				|| O.Exhaustion > Tuning->FallBackExhaustion || !IsInFront(O, S.Position))
			{
				continue;
			}
			// Les lanciers immobiles ne comptent pas ici : il les contourne à distance de sécurité (SteerClear).
			const bool bComing = O.Act == EABSoldierAct::Engage || O.Act == EABSoldierAct::Fight || O.Act == EABSoldierAct::Advance;
			const float D = FVector2D::Distance(S.Position, O.Position);
			if (bComing && D < Tuning->CavalryFootThreatRadius && CanSee(S, Sight1352, O.Position))
			{
				ThreatCenter += O.Position;
				++ThreatCount;
				ClosestThreat = FMath::Min(ClosestThreat, D);
			}
		}
		const bool bBusyWithSoftTarget = Soldiers.IsValidIndex(S.TargetId) && S.Act == EABSoldierAct::Fight
			&& (Soldiers[S.TargetId].Act == EABSoldierAct::Flee || IsRanged(Soldiers[S.TargetId]))
			&& ClosestThreat > ReachOf(S) * 3.f;
		if (ThreatCount >= Tuning->CavalryFootThreatCount && !bBusyWithSoftTarget)
		{
			Disengage(ThreatCenter / ThreatCount);
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un cavalier (camp %d) voit %d fantassins arriver et dégage"), BattleTime, S.Team, ThreatCount);
		}
	}

	// Il dégage : au galop jusqu'à son point de ralliement, puis il souffle face à l'ennemi avant de repartir.
	if (S.DisengageTimer > 0.f)
	{
		S.TargetId = INDEX_NONE;
		if (FVector2D::Distance(S.Position, S.RegroupPoint) > 300.f)
		{
			S.Act = EABSoldierAct::FallBack;
			S.Goal = S.RegroupPoint;
			S.bRun = true;
			SteerClear(INDEX_NONE);
		}
		else
		{
			S.Act = EABSoldierAct::Hold;
			S.Goal = S.Position;
			if (Nearest)
			{
				S.FaceYaw = YawFromDir(Nearest->Position - S.Position);
				S.bHasFaceYaw = true;
			}
		}
		return;
	}

	// La cible, parmi ce qu'il voit : archers d'abord, puis fuyards, puis toute troupe vulnérable,
	// puis le reste, lanciers en dernier. Pas d'archer en vue : il passe à autre chose.
	// Jamais la troupe qu'il vient de refuser ; il garde volontiers la cible qu'il a déjà.
	// Vulnérable : à bout, déjà occupé en mêlée avec un autre, isolé de ses camarades,
	// ou pris de flanc ou de dos (il ne regarde pas vers le cavalier).
	auto IsVulnerable = [this, &S](const FABSoldier& O)
	{
		if (O.Exhaustion > Tuning->FallBackExhaustion || !IsInFront(O, S.Position)
			|| (O.Act == EABSoldierAct::Fight && O.TargetId != S.Id))
		{
			return true;
		}
		FABNearList Near1415;
		GatherNear(O.Position, Tuning->CrowdRadius, Near1415);
		for (const int32 NearId : Near1415)
		{
			const FABSoldier& Ally = Soldiers[NearId];
			if (Ally.Id != O.Id && Ally.Team == O.Team && Ally.IsActive()
				&& FVector2D::Distance(Ally.Position, O.Position) < Tuning->CrowdRadius)
			{
				return false;
			}
		}
		return true;	// personne autour de lui
	};
	const FABSoldier* Target = nullptr;
	float BestScore = FLT_MAX;
	const float MinPrefer = FMath::Min(FMath::Min(Tuning->PreferRanged, Tuning->PreferFleeing), FMath::Min(Tuning->PreferVulnerable, 1.f));
	const FABSight Sight1427 = SightOf(S);	// calculée une fois pour toute la boucle
	FABNearList Near1427;
	GatherSight(S, Sight1427, FMath::Max(Sight1427.Range, Tuning->SenseRadius), Near1427);
	for (const int32 NearId : Near1427)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team == S.Team || !O.IsAlive() || O.SquadId == S.RefusedSquadId)
		{
			continue;
		}
		float Score = FVector2D::Distance(S.Position, O.Position);
		// Trop loin pour battre la meilleure cible trouvée, même avec le meilleur coefficient : inutile de regarder
		// s'il la voit ou s'il est vulnérable (coûteux). Résultat identique.
		if (Score * MinPrefer * (O.Id == S.TargetId ? 0.8f : 1.f) * 0.999f >= BestScore || !CanSee(S, Sight1427, O.Position))
		{
			continue;
		}
		if (O.Act == EABSoldierAct::Flee)
		{
			Score *= Tuning->PreferFleeing;
		}
		else if (TroopOf(O)->Range > 0.f)
		{
			Score *= Tuning->PreferRanged;
		}
		else if (IsVulnerable(O))
		{
			Score *= Tuning->PreferVulnerable;
		}
		else if (HasSpear(O))
		{
			Score *= Tuning->PreferSpearmen;
		}
		// Un cavalier n'aime pas combattre en forêt, dans la boue ou en forte pente : la cible y paraît plus loin.
		if (Tuning->bUseHeat && Tuning->CavalryTerrainPenalty > 0.f)
		{
			Score *= 1.f + Tuning->CavalryTerrainPenalty * FMath::Max(TerrainSlowness(O.Position, (O.Position - S.Position).GetSafeNormal(), true), 0.f);
		}
		if (O.Id == S.TargetId)
		{
			Score *= 0.8f;
		}
		if (Score < BestScore)
		{
			BestScore = Score;
			Target = &O;
		}
	}

	if (!Target)
	{
		// Personne en vue : il part à la recherche de l'ennemi, au trot.
		S.TargetId = INDEX_NONE;
		S.bChargeLanded = false;
		const FVector2D EnemyHome = TeamHome[1 - S.Team];
		if (FVector2D::Distance(S.Position, EnemyHome) > Tuning->ArrivalDistance)
		{
			S.Act = EABSoldierAct::Advance;
			S.Goal = SteerAround(S, EnemyHome);
			SteerClear(INDEX_NONE);
		}
		else
		{
			S.Act = EABSoldierAct::Hold;
			S.Goal = S.Position;
		}
		return;
	}

	const FABSoldier& T = *Target;
	const float Dist = FVector2D::Distance(S.Position, T.Position);
	if (Dist > Tuning->CavalryChargeDistance)
	{
		S.bChargeLanded = false;	// assez loin : une nouvelle charge est possible
	}

	// Des archers (qui ne fuient pas) : il pèse la menace. Celle du camp ennemi à la cible et sur le trajet (le pire point),
	// contre la force de sa propre troupe autour de lui. Trop protégés : il tourne autour, à distance de sécurité, en
	// attendant une faille. Dès que la menace passe sous sa force × CavalryAttackRatio, il s'engouffre dans la brèche.
	bool bBreach = false;
	if (TroopOf(T)->Range > 0.f && T.Act != EABSoldierAct::Flee)
	{
		const bool bHeat = Tuning->bUseHeat && HeatW > 0;
		float EnemyThreat = bHeat ? HeatAt(T.Position, T.Team) : ThreatAt(T.Position, T.Team);
		for (float F : { 0.33f, 0.66f })
		{
			{
				const FVector2D P = FMath::Lerp(S.Position, T.Position, F);
				EnemyThreat = FMath::Max(EnemyThreat, bHeat ? HeatAt(P, T.Team) : ThreatAt(P, T.Team));
			}
		}
		const float OwnThreat = bHeat ? HeatAt(S.Position, S.Team) : ThreatAt(S.Position, S.Team);
		bBreach = EnemyThreat <= OwnThreat * Tuning->CavalryAttackRatio;
		if (bBreach == S.bOrbiting && S.Id == Squad.OfficerId)
		{
			UE_LOG(LogAutoBattler, Log, TEXT("[THREAT] [%.1f s] Cavalerie (camp %d) : menace ennemie %.1f, force %.1f -> %s"),
				BattleTime, S.Team, EnemyThreat, OwnThreat, bBreach ? TEXT("brèche, on fonce") : TEXT("trop gardé, on tourne autour"));
		}
		S.bOrbiting = !bBreach;
		if (!bBreach)
		{
			// Il tourne autour de la cible dans le sens où il galope déjà.
			FVector2D Radial = (S.Position - T.Position).GetSafeNormal();
			if (Radial.IsNearlyZero())
			{
				Radial = -TeamForward[T.Team];
			}
			const FVector2D Heading = DirFromYaw(S.Facing);
			const float Cross = Radial.X * Heading.Y - Radial.Y * Heading.X;
			const float Side = FMath::Abs(Cross) > 0.05f ? FMath::Sign(Cross) : (S.Id % 2 ? 1.f : -1.f);
			float StepDeg = Tuning->CavalryOrbitStep * Side;
			if (bHeat)
			{
				// Il cherche le côté le plus froid de la troupe (flancs, dos) sur un cercle autour de la cible,
				// et tourne vers lui par le chemin le plus court, sans dépasser son pas d'orbite.
				const float RadialYaw = YawFromDir(Radial);
				float BestCost = FLT_MAX;
				float BestDelta = StepDeg;
				for (int32 K = 0; K < 12; ++K)
				{
					const float Delta = FMath::FindDeltaAngleDegrees(RadialYaw, RadialYaw + K * 30.f);
					const FVector2D Dir = DirFromYaw(RadialYaw + Delta);
					const FVector2D P = T.Position + Dir * Tuning->CavalryOrbitRadius;
					const float Cost = HeatAt(P, T.Team) + Tuning->TerrainAversion * 2.f * TerrainSlowness(P, -Dir, true)
						+ FMath::Abs(Delta) * 0.005f;
					if (Cost < BestCost)
					{
						BestCost = Cost;
						BestDelta = Delta;
					}
				}
				if (FMath::Abs(BestDelta) > 1.f)
				{
					StepDeg = FMath::Sign(BestDelta) * Tuning->CavalryOrbitStep;
				}
			}
			const float A = FMath::DegreesToRadians(StepDeg);
			const FVector2D Next(Radial.X * FMath::Cos(A) - Radial.Y * FMath::Sin(A), Radial.X * FMath::Sin(A) + Radial.Y * FMath::Cos(A));
			S.TargetId = T.Id;
			S.Act = EABSoldierAct::Engage;
			S.Goal = T.Position + Next * Tuning->CavalryOrbitRadius;
			S.bRun = false;
			S.bCharging = false;
			S.bChargeLanded = false;
			SteerClear(INDEX_NONE);
			return;
		}
	}
	else
	{
		S.bOrbiting = false;
	}

	// Trop de lances plantées tournées vers lui entre lui et sa cible : le cheval refuse, il se dérobe
	// et va chercher ailleurs. De flanc, ou avant que les piques soient plantées, il passe.
	// Dans une brèche qu'il a jugée ouverte, il ne refuse pas : il fonce.
	// Charge sans espoir (la chaleur ennemie à l'impact domine la sienne) : il se dérobe aussi, au lieu de se suicider.
	const bool bHopeless = T.Act != EABSoldierAct::Flee && TroopOf(T)->Range <= 0.f && !ChargeIsWorth(S, T.Position);
	if (!bBreach && Dist < Tuning->RefuseCheckDistance
		&& (bHopeless || CountPlantedSpears(S, T.Position, Tuning->RefuseRadius) >= Tuning->RefuseSpears))
	{
		S.RefusedSquadId = T.SquadId;
		S.RefuseTimer = Tuning->RefuseTime;
		Disengage(T.Position);
		S.Act = EABSoldierAct::FallBack;
		S.Goal = S.RegroupPoint;
		S.bRun = true;
		S.TargetId = INDEX_NONE;
		UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un cavalier (camp %d) refuse les lances et se dérobe"), BattleTime, S.Team);
		return;
	}

	// Archers et fuyards : il reste au contact pour finir le travail. Une troupe qui tient : après le choc, il dégage.
	const bool bSoftTarget = T.Act == EABSoldierAct::Flee || TroopOf(T)->Range > 0.f;
	if (Dist <= StrikeRange && !bSoftTarget && S.bChargeLanded)
	{
		Disengage(T.Position);
		S.Act = EABSoldierAct::FallBack;
		S.Goal = S.RegroupPoint;
		S.bRun = true;
		S.TargetId = INDEX_NONE;
		return;
	}

	S.TargetId = T.Id;
	S.Goal = T.Position;
	S.FaceYaw = YawFromDir(T.Position - S.Position);
	S.bHasFaceYaw = true;
	// La charge dure jusqu'au premier coup : bonus à l'impact, mais il se défend mal.
	S.bCharging = !S.bChargeLanded && Dist < Tuning->CavalryChargeDistance;
	if (Dist <= StrikeRange)
	{
		S.Act = EABSoldierAct::Fight;
		return;
	}
	// Au trot jusqu'à portée de charge, puis au galop.
	S.Act = EABSoldierAct::Engage;
	S.bRun = S.bCharging || bSoftTarget;
	S.Goal = SteerAround(S, T.Position);
	// Même au galop, il contourne les lances tournées vers lui (celles de sa cible comprises si c'est un lancier :
	// il ne charge pas une pointe de face).
	SteerClear(HasSpear(T) ? INDEX_NONE : T.Id);
}

void UABBattleSubsystem::OfficerShouts(FABSquadState& Squad)
{
	if (!Soldiers.IsValidIndex(Squad.OfficerId) || !Soldiers[Squad.OfficerId].IsActive())
	{
		Squad.Shout = EABShout::None;
		return;
	}
	const FABSoldier& Officer = Soldiers[Squad.OfficerId];
	const UABTroopData* Troop = Squad.Troop;
	// Une troupe de tir qui n'a plus de flèches se comporte comme de l'infanterie.
	bool bRanged = false;
	for (int32 Id : Squad.Members)
	{
		bRanged |= Soldiers[Id].IsActive() && IsRanged(Soldiers[Id]);
	}

	// Ce que voit l'officier (vision large, peu touchée par l'épuisement).
	const FABSoldier* NearestInfantry = nullptr;
	const FABSoldier* NearestAny = nullptr;
	const FABSoldier* NearestRider = nullptr;
	const FABSoldier* NearestFoot = nullptr;	// ennemi à pied (on ne charge pas des cavaliers)
	float NearestFootDist = FLT_MAX;
	const FABSoldier* BestShootTarget = nullptr;
	float BestShootScore = FLT_MAX;
	float NearestInfantryDist = FLT_MAX;
	float NearestAnyDist = FLT_MAX;
	float NearestRiderDist = FLT_MAX;
	const FABSight Sight1609 = SightOf(Officer);	// calculée une fois pour toute la boucle
	FABNearList Near1609;
	GatherNear(Officer.Position, FMath::Max(Sight1609.Range, Tuning->SenseRadius), Near1609);
	for (const int32 NearId : Near1609)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team == Squad.Team || !O.IsActive() || !CanSee(Officer, Sight1609, O.Position))
		{
			continue;
		}
		const float D = FVector2D::Distance(Squad.Centroid, O.Position);
		if (D < NearestAnyDist) { NearestAnyDist = D; NearestAny = &O; }
		if (!IsRanged(O) && D < NearestInfantryDist) { NearestInfantryDist = D; NearestInfantry = &O; }
		if (IsMounted(O) && D < NearestRiderDist) { NearestRiderDist = D; NearestRider = &O; }
		if (!IsMounted(O) && D < NearestFootDist) { NearestFootDist = D; NearestFoot = &O; }
		// Cible désignée aux archers : la plus proche, mais une cible lente d'abord (comme chaque archer).
		const float ShootScore = D * (1.f + O.Speed / FMath::Max(Tuning->FastTargetSpeed, 1.f));
		if (Troop && D <= Troop->Range && ShootScore < BestShootScore) { BestShootScore = ShootScore; BestShootTarget = &O; }
	}
	// Une troupe de lanciers : la moitié au moins de ses hommes a encore sa lance en main.
	int32 SpearsInHand = 0;
	int32 ActiveMembers = 0;
	for (int32 Id : Squad.Members)
	{
		if (Soldiers[Id].IsActive() && Soldiers[Id].Place == EABPlace::Fighter)
		{
			++ActiveMembers;
			SpearsInHand += HasSpear(Soldiers[Id]) ? 1 : 0;
		}
	}
	const bool bSpearSquad = ActiveMembers > 0 && SpearsInHand * 2 >= ActiveMembers;

	// Une vraie masse de cavaliers tout près : au moins TightenRiders cavaliers actifs à moins de TightenRadius du centre
	// de la troupe. Un cavalier seul qui tourne autour ne fait ni serrer les rangs ni coucher les lances.
	int32 RidersClose = 0;
	const FABSight Sight1640 = SightOf(Officer);	// calculée une fois pour toute la boucle
	FABNearList Near1640;
	// Seuls comptent les cavaliers à moins de TightenRadius du centre de la troupe.
	GatherNear(Squad.Centroid, Tuning->TightenRadius, Near1640);
	for (const int32 NearId : Near1640)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team != Squad.Team && O.IsActive() && IsMounted(O)
			&& FVector2D::Distance(Squad.Centroid, O.Position) < Tuning->TightenRadius && CanSee(Officer, Sight1640, O.Position))
		{
			++RidersClose;
		}
	}
	const bool bRiderMass = RidersClose >= Tuning->TightenRiders;

	// Lanciers : d'où viennent les menaces (cavaliers à moins de TightenRadius s'ils sont en masse, fantassins à moins
	// de ChargeDistance) ? D'une seule direction : piques en ligne vers elle. De plusieurs côtés, ou de flanc ou de dos : en carré.
	FVector2D SpearThreatSum = FVector2D::ZeroVector;
	TArray<FVector2D, TInlineAllocator<16>> SpearThreatDirs;
	if (bSpearSquad)
	{
		const FABSight Sight1656 = SightOf(Officer);	// calculée une fois pour toute la boucle
		FABNearList Near1656;
		// Seuls comptent les ennemis à moins de TightenRadius (cavaliers) ou ChargeDistance (fantassins) du centre.
		GatherNear(Squad.Centroid, FMath::Max(Tuning->TightenRadius, Tuning->ChargeDistance), Near1656);
		for (const int32 NearId : Near1656)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team == Squad.Team || !O.IsActive() || IsRanged(O) || (IsMounted(O) && !bRiderMass) || !CanSee(Officer, Sight1656, O.Position))
			{
				continue;
			}
			const float D = FVector2D::Distance(Squad.Centroid, O.Position);
			if (D < (IsMounted(O) ? Tuning->TightenRadius : Tuning->ChargeDistance) && D > 1.f)
			{
				const FVector2D Dir = (O.Position - Squad.Centroid) / D;
				SpearThreatSum += Dir;
				SpearThreatDirs.Add(Dir);
			}
		}
	}
	EABShout SpearShout = EABShout::None;
	FVector2D SpearDir = FVector2D::ZeroVector;
	if (SpearThreatDirs.Num() > 0)
	{
		SpearDir = SpearThreatSum.GetSafeNormal();
		float Spread = SpearDir.IsNearlyZero() ? 180.f : 0.f;	// menaces qui s'annulent : elles viennent de partout
		for (const FVector2D& Dir : SpearThreatDirs)
		{
			Spread = FMath::Max(Spread, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(Dir, SpearDir), -1.f, 1.f))));
		}
		// Les gardes des archers restent en ligne entre la menace et leurs archers, sauf devant une masse de cavaliers : carré autour d'eux.
		const bool bGuarding = Squads.IsValidIndex(Squad.GuardedSquadId) && Squads[Squad.GuardedSquadId].InRanks > 0;
		SpearShout = (bGuarding ? bRiderMass : Spread > Tuning->SquareAngle) ? EABShout::SpearSquare : EABShout::SpearLine;
		if (SpearDir.IsNearlyZero())
		{
			SpearDir = TeamForward[Squad.Team];
		}
	}

	bool bSomeoneFighting = false;
	bool bUnderArrows = false;
	int32 ShieldBearers = 0;
	int32 ActiveCount = 0;
	for (int32 Id : Squad.Members)
	{
		bSomeoneFighting |= Soldiers[Id].Act == EABSoldierAct::Fight;
		bUnderArrows |= Soldiers[Id].IsActive() && Soldiers[Id].ArrowAlertTimer > 0.f;
		if (Soldiers[Id].IsActive())
		{
			++ActiveCount;
			ShieldBearers += Soldiers[Id].Shield != EABShieldType::None ? 1 : 0;
		}
	}
	// « Boucliers ! » n'a de sens que si la majorité de ses hommes en a un.
	bUnderArrows &= ShieldBearers * 2 > ActiveCount;

	const EABShout Before = Squad.Shout;
	EABShout Shout = EABShout::Hold;
	if (bRanged)
	{
		if (NearestInfantry && NearestInfantryDist < Tuning->ArcherDangerDistance)
		{
			Shout = EABShout::FallBack;
			Squad.ShoutDir = (Squad.Centroid - NearestInfantry->Position).GetSafeNormal();
		}
		else if (BestShootTarget)
		{
			Shout = EABShout::Shoot;
			Squad.ShoutTargetId = BestShootTarget->Id;
			// Les archers voient dans un cercle autour de cette cible : ils y choisissent leurs propres cibles.
			Squad.ZoneCenter = BestShootTarget->Position;
			Squad.ZoneUntil = BattleTime + Tuning->ArcherZoneHold;
		}
	}
	else
	{
		if (bSomeoneFighting && Squad.AverageExhaustion > Tuning->OrderedFallBackExhaustion)
		{
			Shout = EABShout::FallBack;
			Squad.ShoutDir = NearestAny ? (Squad.Centroid - NearestAny->Position).GetSafeNormal() : -TeamForward[Squad.Team];
		}
		else if (SpearShout != EABShout::None)
		{
			// L'ennemi approche : l'officier fait coucher les lances, en ligne ou en carré.
			Shout = SpearShout;
			Squad.ShoutDir = SpearDir;
		}
		else if (NearestFoot && NearestFootDist < Tuning->ChargeDistance && Squad.AverageExhaustion < Tuning->ChargeExhaustion)
		{
			Shout = EABShout::Charge;
		}
		else if (!IsMounted(Officer) && NearestRider && bRiderMass)
		{
			// Une masse de cavaliers tout près et personne à pied à charger : on se serre en bloc face à eux,
			// sans courir après (ils sont plus rapides et n'attendent que ça).
			Shout = EABShout::Tighten;
			Squad.ShoutDir = (NearestRider->Position - Squad.Centroid).GetSafeNormal();
		}
		else if (bUnderArrows && !(NearestInfantry && NearestInfantryDist < Tuning->ChargeDistance))
		{
			Shout = EABShout::Shields;
		}
		else if (NearestAny && NearestAnyDist < Tuning->TightenDistance)
		{
			// La menace vient-elle de face ou du flanc de la troupe ?
			const FVector2D ToThreat = (NearestAny->Position - Squad.Centroid).GetSafeNormal();
			const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(ToThreat, TeamForward[Squad.Team]), -1.f, 1.f)));
			if (Angle > 60.f)
			{
				Shout = EABShout::FaceThreat;
				Squad.ShoutDir = ToThreat;
			}
			else
			{
				// De face : on avance (serrer les rangs est réservé à une masse de cavaliers tout près).
				Shout = EABShout::Advance;
			}
		}
		else
		{
			Shout = EABShout::Advance;
		}
	}

	// Les gardes des archers ne chargent pas et n'avancent pas : ils tiennent leur place devant eux.
	if (Squads.IsValidIndex(Squad.GuardedSquadId) && Squads[Squad.GuardedSquadId].InRanks > 0
		&& (Shout == EABShout::Charge || Shout == EABShout::Advance))
	{
		Shout = EABShout::Hold;
	}

	// Il ne change pas d'avis à chaque instant : un ordre tient un moment, sauf pour faire reculer, former le carré,
	// ou coucher les piques quand elles ne l'étaient pas.
	Squad.ShoutAge += Squad.ShoutPace;
	// Rythme variable : loin de tout ennemi l'officier réfléchit rarement (ShoutIntervalFar), au contact toutes les ShoutInterval secondes.
	Squad.ShoutPace = NearestAny
		? FMath::Lerp(Tuning->ShoutInterval, Tuning->ShoutIntervalFar, FMath::Clamp((NearestAnyDist - Tuning->ShoutNearDistance) / FMath::Max(Tuning->ShoutFarDistance - Tuning->ShoutNearDistance, 1.f), 0.f, 1.f))
		: Tuning->ShoutIntervalFar;
	const bool bUrgent = Shout == EABShout::FallBack || Shout == EABShout::SpearSquare
		|| (Shout == EABShout::SpearLine && Before != EABShout::SpearSquare);
	if (Shout != Before && Before != EABShout::None && !bUrgent && Squad.ShoutAge < Tuning->MinShoutTime)
	{
		Shout = Before;
	}
	if (Shout != Before)
	{
		Squad.ShoutAge = 0.f;
	}

	if (Shout == EABShout::FallBack && Before != EABShout::FallBack)
	{
		Squad.ShoutPoint = Squad.Centroid + Squad.ShoutDir * Tuning->FallBackDistance;
	}
	Squad.Shout = Shout;
	if (Shout != Before)
	{
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] Officier des %s n°%d (camp %d) : %s"), BattleTime,
			*Troop->DisplayName.ToString(), Squad.Id, Squad.Team, ShoutName(Shout));
	}
}

// =====================================================================
// Épuisement
// =====================================================================

void UABBattleSubsystem::Exhaust(FABSoldier& S, float Amount) const
{
	if (Amount > 0.f)
	{
		// Ce qui aide à tenir : l'expérience, le rang, la voix de l'officier, des camarades autour.
		Amount *= 1.f - S.Experience * Tuning->ExperienceBrake;
		if (S.Place == EABPlace::Officer) { Amount *= Tuning->OfficerBrake; }
		if (S.bHearsOfficer) { Amount *= Tuning->HearsOfficerBrake; }
		if (S.NearbyAllies >= 3) { Amount *= Tuning->CrowdBrake; }
	}
	S.Exhaustion = FMath::Clamp(S.Exhaustion + Amount, 0.f, 100.f);
}

float UABBattleSubsystem::ExhaustionFloor(const FABSoldier& S) const
{
	const float Wounds = 1.f - S.HitPoints / FMath::Max(TroopOf(S)->HitPoints, 1.f);
	return FMath::Min(S.Weight * Tuning->WeightFloor + FMath::Clamp(Wounds, 0.f, 1.f) * Tuning->WoundFloor, 100.f);
}

void UABBattleSubsystem::Witness(const FABSoldier& Subject, float AllyAmount, float EnemyRelief)
{
	// Ceux qui voient la scène en sont affectés.
	FABNearList Near1831;
	GatherNear(Subject.Position, Tuning->AllyEventRadius, Near1831);
	for (const int32 NearId : Near1831)
	{
		FABSoldier& O = Soldiers[NearId];
		if (O.Id == Subject.Id || !O.IsAlive())
		{
			continue;
		}
		const float Dist = FVector2D::Distance(O.Position, Subject.Position);
		if (Dist > Tuning->AllyEventRadius || (Dist > Tuning->CloseEventRadius && !CanSee(O, Subject.Position)))
		{
			continue;
		}
		if (O.Team == Subject.Team)
		{
			// Ça touche surtout ceux qui sont tout près ; plus loin, moins.
			const float Closeness = FMath::Clamp(1.f - Dist / Tuning->AllyEventRadius, 0.3f, 1.f);
			Exhaust(O, AllyAmount * Closeness);
		}
		else
		{
			// Soulagement, sans descendre sous le plancher de ses blessures.
			O.Exhaustion = FMath::Max(FMath::Min(ExhaustionFloor(O), O.Exhaustion), O.Exhaustion - EnemyRelief);
		}
	}
}

void UABBattleSubsystem::StartFleeing(FABSoldier& S)
{
	Stamp(EABInfluenceEvent::SoldierFled, S.Position, S.Team);
	S.Act = EABSoldierAct::Flee;
	S.TargetId = INDEX_NONE;
	S.Goal = FleePoint(S);
	S.bRun = true;
	S.bBackward = false;
	S.bHasFaceYaw = false;
	S.CalmTimer = 0.f;
	UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un soldat (camp %d) s'enfuit"), BattleTime, S.Team);
	// La peur se voit et se propage.
	Witness(S, Tuning->AllyFleeExhaustion, 0.f);
}

void UABBattleSubsystem::UpdateExhaustion(FABSoldier& S, float Dt)
{
	const bool bStruck = S.bStruck;
	S.bStruck = false;
	S.ArrowAlertTimer = FMath::Max(0.f, S.ArrowAlertTimer - Dt);

	// Au calme = aucun ennemi menaçant en vue.
	S.CalmTimer = S.Threat < 0.1f ? S.CalmTimer + Dt : 0.f;

	// 1. Effort : courir, marcher, frapper. L'équipement pèse.
	const float Load = 1.f + S.Weight / FMath::Max(Tuning->WeightEffort, 1.f);
	const bool bIsRunning = S.bRun && S.Speed > 1.f;	// pas bRunning : masquerait le membre (bataille en cours)
	float Rise = 0.f;
	if (S.Speed > 1.f)
	{
		Rise += (bIsRunning ? Tuning->RunEffort : Tuning->WalkEffort) * Load * S.TerrainFatigue * Dt;
	}
	if (bStruck)
	{
		Rise += Tuning->StrikeEffort * Load;
	}
	// 2. Danger vu (les coups reçus et les chocs passent par Exhaust au moment où ils arrivent).
	Rise += FMath::Min(S.Threat, 1.f) * Tuning->DangerExhaustion * Dt;
	Exhaust(S, Rise);

	// 3. Repos : au calme, sans courir ni frapper. Plus vite près de son officier. Pas sous le plancher des blessures.
	if (S.CalmTimer >= Tuning->CalmDelay && !bIsRunning && !bStruck)
	{
		const FABSquadState& Squad = Squads[S.SquadId];
		const bool bOfficerNear = S.bHearsOfficer
			|| (Soldiers.IsValidIndex(Squad.OfficerId) && Squad.OfficerId != S.Id && Soldiers[Squad.OfficerId].IsActive()
				&& FVector2D::Distance(Soldiers[Squad.OfficerId].Position, S.Position) <= Tuning->VoiceRange);
		const float Floor = ExhaustionFloor(S);
		if (S.Exhaustion > Floor)
		{
			const float Rest = Tuning->RestRecovery * (bOfficerNear ? Tuning->OfficerRallyFactor : 1.f) * Dt;
			S.Exhaustion = FMath::Max(Floor, S.Exhaustion - Rest);
		}
	}

	if (S.Act == EABSoldierAct::Flee)
	{
		return;	// le ralliement se décide dans Decide
	}

	// 4. Rupture : il fuit.
	if (S.Exhaustion >= S.BreakPoint)
	{
		StartFleeing(S);
		return;
	}

	// 5. Départs isolés : un blessé à bout peut lâcher pied seul.
	if (S.Place == EABPlace::Fighter && S.IsActive() && S.Exhaustion > Tuning->LeaveExhaustion)
	{
		const float Wounds = 1.f - S.HitPoints / FMath::Max(TroopOf(S)->HitPoints, 1.f);
		const float Shaken = FMath::Clamp((S.Exhaustion - Tuning->LeaveExhaustion) / FMath::Max(S.BreakPoint - Tuning->LeaveExhaustion, 1.f), 0.f, 1.f);
		if (Rng.FRand() < Tuning->LeaveRate * Wounds * Shaken * Dt)
		{
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un soldat (camp %d) quitte sa troupe"), BattleTime, S.Team);
			StartFleeing(S);
		}
	}
}

// =====================================================================
// Déplacement
// =====================================================================

void UABBattleSubsystem::Move(FABSoldier& S, float Dt)
{
	if (S.Act == EABSoldierAct::Ready)
	{
		S.Speed = 0.f;
		return;
	}
	const UABTroopData* Troop = TroopOf(S);
	const FABSquadState& Squad = Squads[S.SquadId];

	// Fuyard arrivé au bord : il quitte le terrain.
	if (S.Act == EABSoldierAct::Flee && FVector2D::Distance(S.Position, FleePoint(S)) < 300.f)
	{
		S.Act = EABSoldierAct::Gone;
		S.Speed = 0.f;
		return;
	}

	S.SpearSwitchTimer = FMath::Max(0.f, S.SpearSwitchTimer - Dt);
	S.TerrainFatigue = 1.f;

	// À terre ou occupé avec son pavois : il ne bouge pas. Repoussé par un coup : il recule d'un pas.
	if (S.KnockdownTimer > 0.f || S.PaviseTimer > 0.f)
	{
		S.Speed = 0.f;
		S.SteadyTime += Dt;
		return;
	}
	if (S.StaggerTimer > 0.f)
	{
		const float Back = Troop->WalkSpeed * 0.5f;
		S.Position -= DirFromYaw(S.Facing) * Back * Dt;
		S.Speed = Back;
		S.SteadyTime = 0.f;
		S.StillShots = 0;
		return;
	}

	// 1. Vers son but.
	FVector2D Desired = FVector2D::ZeroVector;
	const FVector2D ToGoal = S.Goal - S.Position;
	const float GoalDist = ToGoal.Size();
	if (GoalDist > 30.f)
	{
		Desired = ToGoal / GoalDist * FMath::Min(1.f, GoalDist / 100.f);
	}
	if (S.Act == EABSoldierAct::Fight && !S.bBackward)
	{
		// En mêlée on ne fait que quelques pas (sauf le lancier qui recule pour garder sa distance).
		Desired *= 0.3f;
	}

	// 2. Lien lâche avec la troupe : on revient vers ses camarades si on s'en éloigne trop.
	if (S.Act != EABSoldierAct::Flee && S.Act != EABSoldierAct::Fight && S.Act != EABSoldierAct::Engage
		&& S.Act != EABSoldierAct::Bandage && Squad.InRanks > 1)
	{
		const bool bTight = S.bHearsOfficer && Squad.Shout == EABShout::Tighten;
		const float Radius = bTight ? Tuning->TightCohesionRadius : Tuning->CohesionRadius;
		const FVector2D ToCenter = Squad.Centroid - S.Position;
		const float D = ToCenter.Size();
		if (D > Radius)
		{
			Desired += ToCenter / D * Tuning->CohesionWeight * FMath::Min((D - Radius) / Radius, 2.f);
		}
	}

	// 2 bis. Au contact ou en route vers lui : un soldat hors de sa box y est rappelé aussi (FormationCombatPull, 0 = jamais).
	if (Tuning->bUseCohesion && Tuning->FormationCombatPull > 0.f && (S.Act == EABSoldierAct::Engage || S.Act == EABSoldierAct::Fight))
	{
		FVector2D Nearest;
		const float Excess = EnvelopeExcess(S, S.Position, Nearest);
		if (Excess > 0.f)
		{
			Desired += (Nearest - S.Position).GetSafeNormal() * Tuning->FormationCombatPull * (IsMounted(S) ? Tuning->MountedFormationFactor : 1.f) * CohesionOf(S) * Excess / (Excess + Tuning->FormationRadius);
		}
	}

	// 3. On ne se marche pas dessus (amis comme ennemis ; les morts sont enjambés).
	FABNearList Near2005;
	GatherNear(S.Position, Tuning->PersonalSpace, Near2005);
	for (const int32 NearId : Near2005)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Id == S.Id || !O.IsAlive())
		{
			continue;
		}
		const FVector2D Away = S.Position - O.Position;
		const float D = Away.Size();
		if (D < Tuning->PersonalSpace && D > KINDA_SMALL_NUMBER)
		{
			// Un fuyard bouscule ses camarades sans s'arrêter.
			const float W = (S.Act == EABSoldierAct::Flee && O.Team == S.Team) ? 0.3f : 1.f;
			Desired += Away / D * (1.f - D / Tuning->PersonalSpace) * Tuning->SeparationWeight * W;
		}
	}

	// Vitesse. Lance couchée : il avance lentement et tourne lentement.
	const bool bSpearDown = HasSpear(S) && S.bSpearLowered;
	const float TurnRate = Tuning->TurnRate * (bSpearDown ? Tuning->SpearLoweredTurn : 1.f);
	const float Strength = FMath::Min(Desired.Size(), 1.f);
	float Speed = 0.f;
	// Archer arrêté pour une volée : il ne bouge pas.
	S.PauseTimer = FMath::Max(0.f, S.PauseTimer - Dt);
	if (Strength > 0.05f && S.PauseTimer <= 0.f)
	{
		Speed = (S.bRun ? Troop->RunSpeed : Troop->WalkSpeed) * Strength;
		if (S.bBackward)
		{
			Speed *= 0.6f;
		}
		if (S.bShieldUp)
		{
			Speed *= Tuning->ShieldUpSpeed;
		}
		// Poids de l'équipement (1 point = 1 % de vitesse en moins).
		Speed *= FMath::Max(0.3f, 1.f - S.Weight / 100.f);
		// Épuisé : il se traîne.
		Speed *= 1.f - Spent(S) * Tuning->ExhaustedSpeed;
		// Jambe touchée ou blessée : il ralentit, il boite, il se traîne. Pièce faussée : elle gêne. Sonné : il titube.
		if (S.SlowTimer > 0.f)
		{
			Speed *= 1.f - S.SlowAmount;
		}
		Speed *= 1.f - S.LegInjury;
		if (S.ArmorHandicap[static_cast<int32>(EABBodyZone::Legs)])
		{
			Speed *= 1.f - Tuning->LegsHandicapSpeed;
		}
		if (S.ArmorHandicap[static_cast<int32>(EABBodyZone::Torso)])
		{
			Speed *= 1.f - Tuning->TorsoHandicapSpeed;
		}
		if (S.bCrawling)
		{
			Speed *= Tuning->CrawlSpeed;
		}
		if (S.StunTimer > 0.f)
		{
			Speed *= Tuning->StunSpeed;
		}
		FVector2D Dir = Desired.GetSafeNormal();
		// Le sol et la pente : vitesse et fatigue (voir ABTerrainSettings).
		if (Terrain && Terrain->HasTerrain())
		{
			const UABTerrainSettings* TS = Terrain->GetSettings();
			const FABSoilType& Soil = Terrain->GetSoilType(S.Position);
			const float Steep = FMath::Clamp(Terrain->GetSlope(S.Position, Dir, 200.f) / FMath::Max(TS->SteepSlope, 0.01f), -1.f, 1.f);
			float SlopeSpeed = 1.f;
			float SlopeFatigue = 1.f;
			if (Steep > 0.f)
			{
				SlopeSpeed -= TS->UphillSpeedLoss * Steep;
				SlopeFatigue += TS->UphillFatigue * Steep;
			}
			else
			{
				SlopeSpeed -= TS->DownhillSpeedLoss * -Steep;
			}
			Speed *= Soil.Speed * SlopeSpeed * Terrain->CliffSpeedFactor(S.Position, Dir, IsMounted(S));
			// Un cheval peut traverser une forêt, mais très lentement.
			if (IsMounted(S) && Terrain->IsForest(S.Position))
			{
				Speed *= TS->MountedForestSpeed;
			}
			S.TerrainFatigue = Soil.Fatigue * SlopeFatigue;
		}
		// « Serrez les rangs ! » : le bloc avance au pas lent, pour rester serré et faire front.
		if (S.bHearsOfficer && Squad.Shout == EABShout::Tighten && !IsMounted(S))
		{
			Speed *= Tuning->TightenSpeed;
		}
		if (bSpearDown)
		{
			// Lance couchée : pas lents, et plus lents encore s'il doit aller de côté ou en arrière.
			Speed *= Tuning->SpearLoweredSpeed;
			if (FVector2D::DotProduct(Dir, DirFromYaw(S.Facing)) < 0.7f)
			{
				Speed *= 0.5f;
			}
		}
		if (IsMounted(S) && S.Act != EABSoldierAct::Fight)
		{
			// Un cheval lancé ne fait pas demi-tour sur place : il va où il regarde et tourne en arc,
			// d'autant plus large qu'il va vite (rayon HorseTurnRadius au galop). Il ne ralentit que si
			// son but est derrière lui et trop près pour l'atteindre en tournant.
			const float WantYaw = YawFromDir(Dir);
			const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Facing, WantYaw));
			const float TurnCircle = Tuning->HorseTurnRadius * Speed / FMath::Max(Troop->RunSpeed, 1.f);
			if (Off > 90.f && GoalDist < TurnCircle * 2.f)
			{
				Speed *= 0.5f;
			}
			const float Radius = FMath::Max(Tuning->HorseTurnRadius * Speed / FMath::Max(Troop->RunSpeed, 1.f), 1.f);
			const float MaxTurn = FMath::Min(FMath::RadiansToDegrees(Speed / Radius), Tuning->TurnRate);
			S.Facing = FMath::FixedTurn(S.Facing, WantYaw, MaxTurn * Dt);
			Dir = DirFromYaw(S.Facing);
		}
		else if (!S.bBackward && S.Act != EABSoldierAct::Fight)
		{
			S.Facing = FMath::FixedTurn(S.Facing, YawFromDir(Dir), TurnRate * Dt);
		}
		FVector2D NewPosition = S.Position + Dir * Speed * Dt;
		if (Terrain && Terrain->HasTerrain())
		{
			const UABTerrainSettings* TS = Terrain->GetSettings();
			// Les troncs sont pleins : on ne les traverse pas.
			NewPosition = Terrain->PushOutOfTrees(NewPosition, TS->TreeCollideRadius);
		}
		S.Position = NewPosition;
	}
	if (S.bHasFaceYaw && (Speed <= 0.f || S.bBackward || S.Act == EABSoldierAct::Fight || S.Act == EABSoldierAct::Advance))
	{
		S.Facing = FMath::FixedTurn(S.Facing, S.FaceYaw, TurnRate * Dt);
	}
	S.Facing = FMath::UnwindDegrees(S.Facing);
	S.Speed = Speed;
	S.SteadyTime = Speed > 10.f ? 0.f : S.SteadyTime + Dt;
	if (Speed > 10.f)
	{
		S.StillShots = 0;	// il a bougé : le bonus d'immobilité repart de zéro
	}
}

// =====================================================================
// Combat
// =====================================================================

void UABBattleSubsystem::Melee(FABSoldier& S, float Dt)
{
	const UABTroopData* Troop = TroopOf(S);
	S.AttackTimer = FMath::Max(0.f, S.AttackTimer - Dt);
	// Sonné, à terre ou le souffle coupé : il ne frappe pas.
	if (S.AttackTimer > 0.f || S.StunTimer > 0.f || S.KnockdownTimer > 0.f || S.WindedTimer > 0.f)
	{
		return;
	}
	// Lance levée, ou en train de la coucher : pas d'attaque possible.
	if (HasSpear(S) && (!S.bSpearLowered || S.SpearSwitchTimer > 0.f))
	{
		return;
	}

	// L'épée frappe plus vite.
	const float Interval = Troop->AttackInterval * (S.WeaponHead == EABWeaponHead::Sword ? Tuning->SwordInterval : 1.f);

	// Frappe sa cible si elle est à portée, sinon l'ennemi le plus proche à portée.
	const float StrikeRange = ReachOf(S) + 50.f;
	FABSoldier* Target = nullptr;
	if (Soldiers.IsValidIndex(S.TargetId))
	{
		FABSoldier& T = Soldiers[S.TargetId];
		if (T.IsAlive() && T.Team != S.Team && FVector2D::Distance(S.Position, T.Position) <= StrikeRange)
		{
			Target = &T;
		}
	}
	if (!Target)
	{
		float Best = StrikeRange;
		const FABSight Sight2152 = SightOf(S);	// calculée une fois pour toute la boucle
		FABNearList Near2152;
		GatherNear(S.Position, StrikeRange, Near2152);
		for (const int32 NearId : Near2152)
		{
			FABSoldier& O = Soldiers[NearId];
			if (O.Team != S.Team && O.IsAlive())
			{
				const float D = FVector2D::Distance(S.Position, O.Position);
				if (D <= Best && CanSee(S, Sight2152, O.Position))
				{
					Best = D;
					Target = &O;
				}
			}
		}
	}
	if (!Target)
	{
		// Plus personne debout à portée : il peut achever un ennemi à terre.
		FABNearList Near2168;
		GatherNear(S.Position, StrikeRange, Near2168);
		for (const int32 NearId : Near2168)
		{
			FABSoldier& O = Soldiers[NearId];
			if (O.Team != S.Team && O.Act == EABSoldierAct::Down && FVector2D::Distance(S.Position, O.Position) <= StrikeRange)
			{
				S.AttackTimer = Interval * Rng.FRandRange(0.8f, 1.2f);
				if (Rng.FRand() < Tuning->FinishChance)
				{
					O.Act = EABSoldierAct::Dead;
					UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un soldat à terre (camp %d) est achevé"), BattleTime, O.Team);
				}
				return;
			}
		}
		return;
	}

	S.AttackTimer = Interval * Rng.FRandRange(0.8f, 1.2f);
	S.bStruck = true;
	S.LastStrikeTime = BattleTime;	// pour l'affichage seulement (élan du coup)
	Strike(S, *Target);
}

void UABBattleSubsystem::Strike(FABSoldier& A, FABSoldier& D)
{
	const UABTroopData* TA = TroopOf(A);
	const UABTroopData* TD = TroopOf(D);

	// 1. Le coup porte-t-il ? Attaque contre défense.
	// Un coup qu'on ne voit pas venir (flanc, dos, fuite) est bien plus dur à parer.
	const bool bUnseen = !CanSee(D, A.Position, /*bWithSense*/ false);
	float Defense = TD->MeleeDefense * DefenseFactor(D);
	if (bUnseen)
	{
		Defense *= Tuning->UnseenDefense;
	}
	// Bouclier levé au-dessus de la tête : il protège mal au corps à corps.
	if (D.bShieldUp)
	{
		Defense *= Tuning->ShieldUpMeleeDefense;
	}
	// Charger, c'est frapper fort à l'impact mais se découvrir.
	if (D.bCharging)
	{
		Defense *= Tuning->ChargeDefense;
	}
	float Attack = TA->MeleeAttack * AttackFactor(A);
	// Trop près pour une arme d'hast ou une lance (sous la moitié de son allonge) : elle frappe mal.
	if ((A.WeaponSize == EABWeaponSize::Polearm || A.WeaponSize == EABWeaponSize::Spear)
		&& FVector2D::Distance(A.Position, D.Position) - 50.f < ReachOf(A) * 0.5f)
	{
		Attack *= Tuning->TooCloseAttack;
	}
	// Une lance contre un cavalier : c'est fait pour ça.
	if (HasSpear(A) && IsMounted(D))
	{
		Attack += TA->AntiCavalry;
	}
	if (A.bCharging)
	{
		// L'élan dépend de la vitesse réelle : ralenti (forêt, boue, pente), le bonus fond.
		const float Pace = FMath::Clamp(A.Speed / FMath::Max(TA->RunSpeed, 1.f), 0.f, 1.f);
		Attack += TA->ChargeBonus * Pace;
		A.bCharging = false;	// l'élan est passé après le premier coup
		A.bChargeLanded = true;
		if (D.bBraced)
		{
			Defense *= Tuning->BracedDefense;
		}
	}
	const float HitChance = Attack / FMath::Max(Attack + Defense, 0.1f);
	if (Rng.FRand() >= HitChance)
	{
		// Paré : ça secoue quand même.
		Exhaust(D, Tuning->ShakenExhaustion);
		return;
	}

	// 2. Il porte. Où ? Selon l'expérience (qui vise le point faible) et le hasard. Puis le score de blessure.
	FABHit Hit;
	Hit.Zone = ChooseMeleeZone(A, D);
	Hit.AttackBonus = A.Experience * Tuning->ExperienceAttackBonus;
	Hit.Head = A.WeaponHead;
	Hit.From = A.Position;
	Hit.bUnseen = bUnseen;
	Hit.bParryable = true;
	ApplyDamage(D, Hit);
}

bool UABBattleSubsystem::ApplyDamage(FABSoldier& V, const FABHit& Hit)
{
	if (!V.IsAlive())
	{
		return false;
	}
	const int32 Z = static_cast<int32>(Hit.Zone);
	const float Crit = Tuning->CriticalScore;
	auto Roll = [&]() { return Rng.FRand() * 100.f * Hit.RollScale + Hit.AttackBonus; };

	// 1. Le score de blessure.
	const float Raw = Roll();
	float Score = 0.f;
	const bool bCritical = Raw >= Crit;
	if (bCritical)
	{
		// Critique : le coup a trouvé une faille. On relance sans armure ; encore critique : on relance et on additionne.
		for (int32 i = 0; i < FMath::Max(1, Tuning->MaxCriticalRolls); ++i)
		{
			const float R = Roll();
			Score += R;
			if (R < Crit)
			{
				break;
			}
		}
	}
	else
	{
		// L'armure se soustrait : celle de la zone, plus le bouclier si le coup vient de face (pas pour une flèche :
		// le bouclier, objet réel, l'aurait déjà arrêtée s'il était sur son trajet), plus le pavois porté dans le dos.
		// Le tout plafonné à 75 : il reste toujours des failles.
		const float ZoneArmor = V.Armor[Z];
		float ShieldPart = 0.f;
		if (!Hit.bArrow && V.Shield != EABShieldType::None && IsInFront(V, Hit.From))
		{
			const FABShieldStats& Sh = ABEquipment::Shield(V.Shield);
			ShieldPart = Hit.Zone == EABBodyZone::Legs ? Sh.LegsArmor : Sh.Armor;
		}
		const float BackPart = (V.bCarriesPavise && Hit.Zone != EABBodyZone::Arms && IsBehind(V, Hit.From)) ? ABEquipment::PaviseBackArmor : 0.f;
		const float Covered = FMath::Min(ZoneArmor + ShieldPart + BackPart, ABEquipment::MaxArmor);

		// Le défenseur : son expérience, et la parade de l'épée face à un coup qu'il voit venir de face.
		float Defense = Covered + V.Experience * Tuning->ExperienceDefenseBonus;
		if (Hit.bParryable && V.WeaponHead == EABWeaponHead::Sword && IsInFront(V, Hit.From)
			&& V.StunTimer <= 0.f && V.KnockdownTimer <= 0.f)
		{
			Defense += Tuning->SwordParry;
		}
		Score = Raw - Defense;

		// Ce que le bouclier (dehors) puis l'armure ont arrêté : ils peuvent s'abîmer.
		const float ShieldStopped = FMath::Clamp(FMath::Min(Raw, ShieldPart), 0.f, Covered);
		const float ArmorStopped = FMath::Clamp(Raw - ShieldStopped, 0.f, FMath::Min(ZoneArmor, Covered - ShieldStopped));
		if (ShieldStopped > 0.f)
		{
			V.ShieldSolidity -= ShieldStopped * Tuning->ShieldWear * (Hit.Head == EABWeaponHead::Axe ? Tuning->AxeShieldWear : 1.f);
			if (V.ShieldSolidity <= 0.f)
			{
				V.Shield = EABShieldType::None;
				V.bShieldUp = false;
				V.Weight = ABEquipment::Weight(V);
				UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Le bouclier du soldat %d casse"), BattleTime, V.Id);
			}
		}
		if (ArmorStopped > 0.f)
		{
			WearArmor(V, Hit.Zone, ArmorStopped, Hit.Head);
		}
	}
	Score = FMath::Max(Score, 0.f);

	// 2. La graduation : le palier donne l'effet (selon la zone) et les PV perdus.
	int32 Band = 0;
	for (int32 i = 0; i < Tuning->BandScores.Num(); ++i)
	{
		if (Score >= Tuning->BandScores[i])
		{
			Band = i + 1;
		}
	}
	const int32 LastBand = Tuning->BandScores.Num();
	if (Band == 0)
	{
		// Arrêté par l'armure, sans effet durable : ça secoue quand même.
		Exhaust(V, Tuning->ShakenExhaustion);
		return false;
	}
	float Lost = Tuning->BandHitPoints.IsValidIndex(Band) ? Tuning->BandHitPoints[Band] : 0.f;
	if (Hit.Head == EABWeaponHead::Axe)
	{
		Lost *= Tuning->AxeHitPoints;
	}
	if (Band < LastBand)
	{
		ApplyWoundEffect(V, Hit.Zone, Band);
	}
	V.HitPoints -= Lost;

	// L'épuisement monte d'autant plus que la blessure est grave.
	const float MaxHP = FMath::Max(TroopOf(V)->HitPoints, 1.f);
	const float Severity = FMath::Clamp(Lost / (MaxHP * Tuning->WoundReference), 0.3f, 2.f);
	Exhaust(V, Tuning->WoundExhaustion * Severity + (Hit.bUnseen ? Tuning->UnseenHitExhaustion : 0.f));
	UE_LOG(LogAutoBattler, VeryVerbose, TEXT("[%.1f s] Soldat %d touché (%s) : score %.0f%s, palier %d, %.0f PV perdus, saigne %.1f PV/s"),
		BattleTime, V.Id, ABEquipment::ZoneName(Hit.Zone), Score, bCritical ? TEXT(" (critique)") : TEXT(""), Band, Lost, V.BleedRate);

	// Dernier palier : hors de combat, quels que soient ses PV. À la tête, il peut en mourir.
	if (Band >= LastBand || V.HitPoints <= 0.f)
	{
		Fall(V);
		if (Band >= LastBand && Hit.Zone == EABBodyZone::Head && Rng.FRand() < Tuning->HeadDeathChance)
		{
			V.Act = EABSoldierAct::Dead;
		}
	}
	return Lost > 0.f;
}

void UABBattleSubsystem::ApplyWoundEffect(FABSoldier& V, EABBodyZone Zone, int32 Band)
{
	auto Bleed = [&V](float Rate) { V.BleedRate += Rate; };
	auto Slow = [&V](float Amount, float Time)
	{
		V.SlowAmount = V.SlowTimer > 0.f ? FMath::Max(V.SlowAmount, Amount) : Amount;
		V.SlowTimer = FMath::Max(V.SlowTimer, Time);
	};
	switch (Zone)
	{
	case EABBodyZone::Head:
		switch (Band)
		{
		case 1: V.StunTimer = FMath::Max(V.StunTimer, Tuning->ShakenTime); break;				// secoué
		case 2: V.StunTimer = FMath::Max(V.StunTimer, Tuning->StunTime); break;					// sonné
		case 3: V.StunTimer = FMath::Max(V.StunTimer, Tuning->HeavyStunTime); Bleed(Tuning->WoundBleed); break;
		default:																				// à terre, saigne fort
			V.KnockdownTimer = FMath::Max(V.KnockdownTimer, Tuning->KnockdownTime);
			V.StunTimer = FMath::Max(V.StunTimer, Tuning->KnockdownTime);
			Bleed(Tuning->SevereWoundBleed);
			break;
		}
		break;
	case EABBodyZone::Torso:
		switch (Band)
		{
		case 1: V.StaggerTimer = FMath::Max(V.StaggerTimer, Tuning->StaggerTime); break;		// recule d'un pas
		case 2:																					// souffle coupé, recule
			V.StaggerTimer = FMath::Max(V.StaggerTimer, Tuning->WindedTime);
			V.WindedTimer = FMath::Max(V.WindedTimer, Tuning->WindedTime);
			break;
		case 3: Bleed(Tuning->WoundBleed); break;												// plaie
		default: Bleed(Tuning->SevereWoundBleed); break;										// plaie grave : il se replie se bander
		}
		break;
	case EABBodyZone::Arms:
		switch (Band)
		{
		case 1: V.GuardDownTimer = FMath::Max(V.GuardDownTimer, Tuning->GuardDownTime); break;	// garde baissée
		case 2:																					// bras engourdi
			V.ArmWeakTimer = Tuning->ArmWeakTime;
			V.ArmWeakAmount = FMath::Max(V.ArmWeakAmount, Tuning->ArmWeak);
			break;
		case 3: V.ArmInjury = FMath::Max(V.ArmInjury, Tuning->ArmInjury); Bleed(Tuning->WoundBleed); break;
		default:
			V.ArmInjury = FMath::Max(V.ArmInjury, Tuning->ArmInjury);
			// Il lâche son bouclier ; sans bouclier, son arme (il tire alors sa dague).
			if (V.Shield != EABShieldType::None)
			{
				V.Shield = EABShieldType::None;
				V.bShieldUp = false;
				V.Weight = ABEquipment::Weight(V);
				UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Le soldat %d lâche son bouclier"), BattleTime, V.Id);
			}
			else if (V.WeaponSize != EABWeaponSize::Short)
			{
				V.WeaponSize = EABWeaponSize::Short;
				V.WeaponHead = EABWeaponHead::Plain;
				UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Le soldat %d lâche son arme et tire sa dague"), BattleTime, V.Id);
			}
			break;
		}
		break;
	case EABBodyZone::Legs:
		switch (Band)
		{
		case 1: Slow(Tuning->StumbleSlow, Tuning->StumbleTime); break;							// trébuche
		case 2: Slow(Tuning->LegSlow, Tuning->LegSlowTime); break;								// ralenti
		case 3: V.LegInjury = FMath::Max(V.LegInjury, Tuning->LegInjury); Bleed(Tuning->WoundBleed); break;	// boite
		default: V.bCrawling = true; break;														// tombe, se traîne
		}
		break;
	default:
		break;
	}
}

void UABBattleSubsystem::WearArmor(FABSoldier& V, EABBodyZone Zone, float Stopped, EABWeaponHead Head)
{
	// Un petit bonus de chance pour l'attaquant : une bonne armure s'abîme lentement.
	const int32 Z = static_cast<int32>(Zone);
	float Chance = Stopped * Tuning->ArmorWearChance;
	if (V.Armor[Z] >= Tuning->HeavyArmor)
	{
		Chance *= 0.5f;
	}
	if (Head == EABWeaponHead::Mace)
	{
		Chance *= Tuning->MaceArmorWear;
	}
	if (Rng.FRand() >= Chance)
	{
		return;
	}
	const float Kind = Rng.FRand();
	const TCHAR* What;
	if (Kind < Tuning->PermanentShare)
	{
		// Mailles rompues, plaque enfoncée : pour de bon.
		V.ArmorBase[Z] = FMath::Max(0.f, V.ArmorBase[Z] - Rng.RandRange(1, 4));
		What = TEXT("abîmée");
	}
	else if (Kind < Tuning->PermanentShare + Tuning->TemporaryShare)
	{
		// Sangle coupée, pièce qui pend : se répare à l'écart.
		V.ArmorTempLoss[Z] = FMath::Max(V.ArmorTempLoss[Z], Tuning->TempArmorLoss);
		What = TEXT("dérangée (à réparer)");
	}
	else
	{
		// Pièce faussée qui gêne : il fera avec, ou la retirera.
		if (V.ArmorRemoved[Z])
		{
			return;
		}
		V.ArmorHandicap[Z] = true;
		What = TEXT("faussée (gênante)");
	}
	V.Armor[Z] = FMath::Max(0.f, V.ArmorBase[Z] - V.ArmorTempLoss[Z]);
	UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Armure du soldat %d (%s) %s : %.0f"), BattleTime, V.Id, ABEquipment::ZoneName(Zone), What, V.Armor[Z]);
}

void UABBattleSubsystem::Fall(FABSoldier& V)
{
	Stamp(EABInfluenceEvent::SoldierFell, V.Position, V.Team);
	// À terre, hors de combat. Il survivra à la bataille, sauf si on l'achève.
	V.HitPoints = 0.f;
	V.Act = EABSoldierAct::Down;
	V.Speed = 0.f;
	V.BleedRate = 0.f;
	V.StunTimer = 0.f;
	V.KnockdownTimer = 0.f;
	V.StaggerTimer = 0.f;
	V.WindedTimer = 0.f;
	V.PaviseTimer = 0.f;
	V.PaviseId = INDEX_NONE;	// un pavois posé reste là où il est
	V.TargetId = INDEX_NONE;
	V.bShieldUp = false;
	Witness(V, Tuning->AllyDeathExhaustion, Tuning->EnemyDeathRelief);

	const FABSquadState& Squad = Squads[V.SquadId];
	if (V.Place == EABPlace::Officer)
	{
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] L'officier des %s (camp %d) est tombé"), BattleTime,
			*Squad.Troop->DisplayName.ToString(), V.Team);
		// Ceux qui étaient à portée de voix l'apprennent.
		for (int32 Id : Squad.Members)
		{
			FABSoldier& Mate = Soldiers[Id];
			if (Mate.IsAlive() && FVector2D::Distance(Mate.Position, V.Position) <= Tuning->VoiceRange)
			{
				Exhaust(Mate, Tuning->OfficerDeathExhaustion);
			}
		}
	}
}

void UABBattleSubsystem::UpdateWounds(FABSoldier& S, float Dt)
{
	// Les effets passagers des coups s'estompent.
	S.StunTimer = FMath::Max(0.f, S.StunTimer - Dt);
	S.KnockdownTimer = FMath::Max(0.f, S.KnockdownTimer - Dt);
	S.StaggerTimer = FMath::Max(0.f, S.StaggerTimer - Dt);
	S.WindedTimer = FMath::Max(0.f, S.WindedTimer - Dt);
	S.GuardDownTimer = FMath::Max(0.f, S.GuardDownTimer - Dt);
	S.ArmWeakTimer = FMath::Max(0.f, S.ArmWeakTimer - Dt);
	if (S.ArmWeakTimer <= 0.f)
	{
		S.ArmWeakAmount = 0.f;
	}
	S.SlowTimer = FMath::Max(0.f, S.SlowTimer - Dt);
	if (S.SlowTimer <= 0.f)
	{
		S.SlowAmount = 0.f;
	}

	if (S.BleedRate <= 0.f)
	{
		return;
	}
	S.HitPoints -= S.BleedRate * Dt;
	if (S.BleedRate < Tuning->SevereBleed)
	{
		// Petite plaie : elle se referme seule.
		S.BleedRate = FMath::Max(0.f, S.BleedRate - Tuning->MinorBleedRecovery * Dt);
	}
	else if (S.Act == EABSoldierAct::Bandage && FVector2D::Distance(S.Position, S.Goal) < 150.f)
	{
		// Plaie grave : à l'écart, il se bande ; une fois fini, le saignement s'arrête et il retourne dans la ligne.
		S.BandageTimer += Dt;
		if (S.BandageTimer >= Tuning->BandageTime)
		{
			S.BleedRate = 0.f;
			S.BandageTimer = 0.f;
			S.Act = EABSoldierAct::Hold;
			S.DecisionTimer = 0.f;
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un blessé (camp %d) s'est bandé et revient"), BattleTime, S.Team);
		}
	}
	if (S.HitPoints <= 0.f)
	{
		Fall(S);
	}
}

void UABBattleSubsystem::UpdateArmorCare(FABSoldier& S, float Dt)
{
	bool bNeedsCare = false;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		bNeedsCare |= S.ArmorTempLoss[Z] > 0.f || S.ArmorHandicap[Z];
	}
	// Il faut être à l'écart de la mêlée, et ne pas courir.
	const bool bSafe = S.NearestSeenEnemy == INDEX_NONE || S.NearestSeenEnemyDist > Tuning->RepairSafeDistance;
	if (!bNeedsCare || !S.IsActive() || S.Act == EABSoldierAct::Fight || S.Speed > 50.f || !bSafe)
	{
		S.RepairTimer = 0.f;
		return;
	}
	S.RepairTimer += Dt;
	if (S.RepairTimer < Tuning->RepairTime)
	{
		return;
	}
	S.RepairTimer = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		// Ce qui était dérangé est remis en place.
		S.ArmorTempLoss[Z] = 0.f;
		// Une pièce faussée ne se répare pas : il la garde avec sa gêne, ou la retire (un vétéran juge mieux).
		if (S.ArmorHandicap[Z] && Rng.FRand() < Tuning->RemovePieceChance + S.Experience * Tuning->RemovePieceExperience)
		{
			S.ArmorHandicap[Z] = false;
			S.ArmorRemoved[Z] = true;
			S.ArmorBase[Z] *= Tuning->RemovedArmorShare;
			UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Le soldat %d retire une pièce gênante (%s)"), BattleTime, S.Id,
				ABEquipment::ZoneName(static_cast<EABBodyZone>(Z)));
		}
		S.Armor[Z] = S.ArmorBase[Z];
	}
	S.Weight = ABEquipment::Weight(S);
}

void UABBattleSubsystem::UpdatePavise(FABSoldier& S, float Dt)
{
	// N'importe quel soldat qui bute dans un pavois ennemi debout le renverse.
	if (S.IsActive())
	{
		for (FABPavise& Pav : Pavises)
		{
			if (Pav.bOnGround && Pav.bStanding && Pav.Team != S.Team && FVector2D::Distance(S.Position, Pav.Position) < 80.f)
			{
				Pav.bStanding = false;
				UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un pavois (camp %d) est renversé"), BattleTime, Pav.Team);
			}
		}
	}
	// En fuite ou plus en état : il abandonne le pavois posé.
	if (!S.IsActive())
	{
		S.PaviseId = INDEX_NONE;
		S.PaviseTimer = 0.f;
		return;
	}

	auto Handle = [&](auto&& Done)
	{
		S.PaviseTimer += Dt;
		if (S.PaviseTimer >= Tuning->PaviseHandleTime)
		{
			S.PaviseTimer = 0.f;
			Done();
		}
	};

	// Il le porte : il le pose devant lui quand il s'arrête pour tirer.
	if (S.bCarriesPavise)
	{
		const bool bWantsCover = S.Act == EABSoldierAct::Shoot && S.Speed < 10.f && S.SteadyTime > 0.5f;
		if (!bWantsCover && S.PaviseTimer <= 0.f)
		{
			return;
		}
		Handle([&]()
		{
			int32 Index = Pavises.IndexOfByPredicate([](const FABPavise& P) { return !P.bOnGround; });
			if (Index == INDEX_NONE)
			{
				Index = Pavises.AddDefaulted();
			}
			FABPavise& Pav = Pavises[Index];
			Pav.Position = S.Position + DirFromYaw(S.Facing) * Tuning->PaviseOffset;
			Pav.Facing = S.Facing;
			Pav.Solidity = ABEquipment::PaviseSolidity;
			Pav.bStanding = true;
			Pav.bOnGround = true;
			Pav.Team = S.Team;
			Pav.SquadId = S.SquadId;
			S.PaviseId = Index;
			S.bCarriesPavise = false;
			S.Weight = ABEquipment::Weight(S);
		});
		return;
	}

	if (!Pavises.IsValidIndex(S.PaviseId))
	{
		S.PaviseTimer = 0.f;
		return;
	}
	FABPavise& Pav = Pavises[S.PaviseId];
	const float Dist = FVector2D::Distance(S.Position, Pav.Position);
	if (!Pav.bOnGround || Dist > 250.f)
	{
		// Parti sans lui (recul, mêlée) : le pavois reste où il est.
		S.PaviseId = INDEX_NONE;
		S.PaviseTimer = 0.f;
		return;
	}
	// Il veut aller ailleurs : il le reprend sur le dos (sauf s'il est brisé).
	if (FVector2D::Distance(S.Goal, Pav.Position) > 300.f && S.Act != EABSoldierAct::Fight)
	{
		if (Pav.Solidity <= 0.f)
		{
			S.PaviseId = INDEX_NONE;
			return;
		}
		Handle([&]()
		{
			Pav.bOnGround = false;
			S.PaviseId = INDEX_NONE;
			S.bCarriesPavise = true;
			S.Weight = ABEquipment::Weight(S);
		});
		return;
	}
	// Renversé : il le relève pour continuer à tirer à l'abri.
	if (!Pav.bStanding && Pav.Solidity > 0.f && S.Act == EABSoldierAct::Shoot)
	{
		Handle([&]()
		{
			Pav.bStanding = true;
			Pav.Facing = S.Facing;
		});
		return;
	}
	S.PaviseTimer = 0.f;
}

EABBodyZone UABBattleSubsystem::ChooseMeleeZone(const FABSoldier& A, const FABSoldier& D)
{
	// Poids = base × (1 + expérience × visée × faiblesse de la zone), puis tirage au hasard.
	// Un vétéran vise donc plus souvent la zone la moins armurée.
	const float Base[ABZoneCount] = { Tuning->HeadWeight, Tuning->TorsoWeight, Tuning->ArmsWeight, Tuning->LegsWeight };
	float MaxArmor = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		MaxArmor = FMath::Max(MaxArmor, D.Armor[Z]);
	}
	float Weights[ABZoneCount];
	float Sum = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		const float Weakness = MaxArmor > 0.f ? 1.f - D.Armor[Z] / MaxArmor : 0.f;
		Weights[Z] = Base[Z] * (1.f + A.Experience * Tuning->AimWeakSpot * Weakness);
		Sum += Weights[Z];
	}
	float Roll = Rng.FRand() * Sum;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		Roll -= Weights[Z];
		if (Roll <= 0.f)
		{
			return static_cast<EABBodyZone>(Z);
		}
	}
	return EABBodyZone::Torso;
}

float UABBattleSubsystem::ReachOf(const FABSoldier& S) const
{
	return ABEquipment::Size(S.WeaponSize).Reach;
}

bool UABBattleSubsystem::IsInFront(const FABSoldier& S, const FVector2D& From) const
{
	return AngleTo(S, From) <= Tuning->FrontAngle;
}

bool UABBattleSubsystem::IsBehind(const FABSoldier& S, const FVector2D& From) const
{
	return AngleTo(S, From) >= 180.f - Tuning->FrontAngle;
}

float UABBattleSubsystem::AttackFactor(const FABSoldier& S) const
{
	float F = (1.f - S.ArmInjury) * (1.f - Spent(S) * Tuning->ExhaustedStrength);
	if (S.ArmWeakTimer > 0.f)
	{
		F *= 1.f - S.ArmWeakAmount;
	}
	if (S.ArmorHandicap[static_cast<int32>(EABBodyZone::Arms)])
	{
		F *= 1.f - Tuning->ArmsHandicapAttack;
	}
	return FMath::Max(F, 0.1f);
}

float UABBattleSubsystem::DefenseFactor(const FABSoldier& S) const
{
	float F = (1.f - S.ArmInjury) * (1.f - Spent(S) * Tuning->ExhaustedStrength);
	if (S.ArmWeakTimer > 0.f)
	{
		F *= 1.f - S.ArmWeakAmount;
	}
	if (S.GuardDownTimer > 0.f)
	{
		F *= Tuning->GuardDownDefense;
	}
	if (S.StunTimer > 0.f || S.KnockdownTimer > 0.f)
	{
		F *= Tuning->StunDefense;
	}
	if (S.bCrawling)
	{
		F *= Tuning->CrawlDefense;
	}
	return FMath::Max(F, 0.1f);
}

int32 UABBattleSubsystem::SegmentHitsPavise(const FVector& A0, const FVector& B0, int32 Team, float& OutT) const
{
	int32 Best = INDEX_NONE;
	OutT = 2.f;
	const FVector AB = B0 - A0;
	for (int32 i = 0; i < Pavises.Num(); ++i)
	{
		const FABPavise& Pav = Pavises[i];
		if (!Pav.bOnGround || !Pav.bStanding || Pav.Team == Team)
		{
			continue;
		}
		// Le pavois est posé sur le sol : on regarde le segment depuis le niveau de ce sol.
		const FVector A = A0 - FVector(0.f, 0.f, GetGroundHeight(Pav.Position));
		const FVector2D Dir = DirFromYaw(Pav.Facing);
		const FVector Normal(Dir.X, Dir.Y, 0.f);
		const FVector Center(Pav.Position, ABEquipment::PaviseHeight * 0.5f);
		const float Denom = FVector::DotProduct(AB, Normal);
		if (FMath::Abs(Denom) < KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const float T = FVector::DotProduct(Center - A, Normal) / Denom;
		if (T < 0.f || T > 1.f || T >= OutT)
		{
			continue;
		}
		const FVector P = A + AB * T;
		const FVector Right(-Dir.Y, Dir.X, 0.f);
		if (FMath::Abs(FVector::DotProduct(P - Center, Right)) > ABEquipment::PaviseHalfWidth || P.Z < 0.f || P.Z > ABEquipment::PaviseHeight)
		{
			continue;
		}
		OutT = T;
		Best = i;
	}
	return Best;
}

void UABBattleSubsystem::Shoot(FABSoldier& S, float Dt)
{
	// Tir entièrement à l'arrêt : jamais en marchant, et il lui faut le temps de se poser avant de bander l'arc.
	if (!IsRanged(S) || S.Act != EABSoldierAct::Shoot || !Soldiers.IsValidIndex(S.TargetId))
	{
		return;
	}
	if (S.Speed > 10.f || S.SteadyTime < Tuning->ShootSettleTime)
	{
		return;	// il s'arrête et se pose ; le rechargement ne compte qu'immobile
	}
	const UABTroopData* Troop = TroopOf(S);
	S.ReloadTimer = FMath::Max(0.f, S.ReloadTimer - Dt);
	if (S.ReloadTimer > 0.f)
	{
		return;
	}

	const FABSoldier& T = Soldiers[S.TargetId];
	if (!T.IsAlive() || FVector2D::Distance(S.Position, T.Position) > Troop->Range)
	{
		return;
	}
	if (!Launch(S, T))
	{
		S.ReloadTimer = 1.f;	// des camarades sur la trajectoire : il attend
		return;
	}

	// Une flèche de plus sans bouger : il trouve son rythme. Le rechargement de la prochaine en profite
	// (rien après la 1re, en partie après la 2e, tout le bonus à partir de la SteadyFullShot-ième).
	++S.StillShots;
	const float Steady = SteadyFactor(S);
	S.ReloadTimer = Troop->ReloadTime * (1.f - Steady * Tuning->SteadyReloadBonus) * Rng.FRandRange(0.85f, 1.15f);
	S.Ammo--;
	if (S.Ammo == 0)
	{
		UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un archer (camp %d) n'a plus de flèches"), BattleTime, S.Team);
	}
}

// =====================================================================
// Projectiles
// =====================================================================

namespace
{
	constexpr float LaunchHeight = 150.f;		// cm : hauteur de l'arc au moment du tir
	constexpr float TraceStep = 0.05f;			// s : pas des trajectoires simulées pour viser
	constexpr float MaxFlightTime = 15.f;

	// Un pas de vol : la pesanteur tire vers le bas, l'air freine.
	void FlightStep(FVector& Pos, FVector& Vel, float Gravity, float Drag, float Dt)
	{
		Vel += (FVector(0.f, 0.f, -Gravity) - Vel * Drag) * Dt;
		Pos += Vel * Dt;
	}

	// Tirage selon une loi normale (Box-Muller) : la plupart des tirs partent près du centre du cône.
	float Gaussian(FRandomStream& Rng)
	{
		const float U1 = FMath::Max(Rng.FRand(), 1e-6f);
		const float U2 = Rng.FRand();
		return FMath::Sqrt(-2.f * FMath::Loge(U1)) * FMath::Cos(2.f * PI * U2);
	}
}

float UABBattleSubsystem::BodyRadius(const FABSoldier& S) const
{
	return 50.f * TroopOf(S)->SoldierScale.X;
}

float UABBattleSubsystem::BodyHeight(const FABSoldier& S) const
{
	// Un soldat tombé est couché : il ne dépasse presque plus du sol.
	return S.IsFallen() ? 30.f : 100.f * TroopOf(S)->SoldierScale.Z;
}

bool UABBattleSubsystem::GetShield(const FABSoldier& S, FVector& OutCenter, FVector& OutNormal, float& OutHalfSize) const
{
	if (S.Shield == EABShieldType::None || !S.IsAlive() || S.Act == EABSoldierAct::Flee)
	{
		return false;
	}
	const FVector2D Dir = DirFromYaw(S.Facing);
	OutHalfSize = ABEquipment::Shield(S.Shield).HalfSize;
	if (S.bShieldUp)
	{
		// Levé : incliné au-dessus de la tête, il arrête ce qui tombe, mais laisse passer ce qui arrive à plat.
		OutCenter = FVector(S.Position + Dir * 25.f, BodyHeight(S) + 10.f);
		OutNormal = FRotator(60.f, S.Facing, 0.f).Vector();
	}
	else
	{
		// Baissé : droit devant le torse.
		OutCenter = FVector(S.Position + Dir * 35.f, 110.f);
		OutNormal = FRotator(0.f, S.Facing, 0.f).Vector();
	}
	return true;
}

bool UABBattleSubsystem::SegmentHitsShield(const FVector& A0, const FVector& B0, const FABSoldier& O, float& OutT) const
{
	FVector Center, Normal;
	float Half;
	if (!GetShield(O, Center, Normal, Half))
	{
		return false;
	}
	// Le bouclier est placé par rapport au sol sous le soldat.
	const FVector Lift(0.f, 0.f, GetGroundHeight(O.Position));
	const FVector A = A0 - Lift;
	const FVector B = B0 - Lift;
	const FVector AB = B - A;
	const float Denom = FVector::DotProduct(AB, Normal);
	if (FMath::Abs(Denom) < KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const float T = FVector::DotProduct(Center - A, Normal) / Denom;
	if (T < 0.f || T > 1.f)
	{
		return false;
	}
	if (FVector::Dist(A + AB * T, Center) > Half)
	{
		return false;
	}
	OutT = T;
	return true;
}

bool UABBattleSubsystem::SegmentHitsBody(const FVector& A0, const FVector& B0, const FABSoldier& O, float& OutT) const
{
	// Le corps se tient sur le sol : on regarde le segment depuis le niveau de ce sol.
	const FVector Lift(0.f, 0.f, GetGroundHeight(O.Position));
	const FVector A = A0 - Lift;
	const FVector B = B0 - Lift;
	const float R = BodyRadius(O);
	const float H = BodyHeight(O);
	const FVector2D A2(A.X, A.Y);
	const FVector2D D2(B.X - A.X, B.Y - A.Y);
	const FVector2D F = A2 - O.Position;
	float Best = 2.f;

	// Entrée par le côté du cylindre.
	const float Qa = FVector2D::DotProduct(D2, D2);
	const float Qb = 2.f * FVector2D::DotProduct(F, D2);
	const float Qc = FVector2D::DotProduct(F, F) - R * R;
	if (Qc <= 0.f)
	{
		// Déjà à l'intérieur (vu de dessus) : touche si la hauteur convient au départ.
		if (A.Z >= 0.f && A.Z <= H) { Best = 0.f; }
	}
	else if (Qa > KINDA_SMALL_NUMBER)
	{
		const float Disc = Qb * Qb - 4.f * Qa * Qc;
		if (Disc >= 0.f)
		{
			const float T = (-Qb - FMath::Sqrt(Disc)) / (2.f * Qa);
			if (T >= 0.f && T <= 1.f)
			{
				const float Z = A.Z + (B.Z - A.Z) * T;
				if (Z >= 0.f && Z <= H) { Best = FMath::Min(Best, T); }
			}
		}
	}
	// Entrée par le dessus (flèche qui tombe sur la tête ou les épaules).
	if (A.Z > H && B.Z <= H)
	{
		const float T = (A.Z - H) / (A.Z - B.Z);
		if ((A2 + D2 * T - O.Position).SizeSquared() <= R * R) { Best = FMath::Min(Best, T); }
	}
	if (Best > 1.f)
	{
		return false;
	}
	OutT = Best;
	return true;
}

float UABBattleSubsystem::SteadyFactor(const FABSoldier& S) const
{
	// StillShots = flèches déjà tirées sans bouger : 0 avant la 1re (aucun bonus), 1 avant la 2e (moitié, si SteadyFullShot = 3),
	// SteadyFullShot − 1 avant la SteadyFullShot-ième et au-delà (bonus complet).
	const int32 Steps = FMath::Max(Tuning->SteadyFullShot - 1, 1);
	return FMath::Clamp(static_cast<float>(S.StillShots) / Steps, 0.f, 1.f);
}

float UABBattleSubsystem::AimSpread(const FABSoldier& S, bool bAssumeSteady, float Dist) const
{
	// De loin, tout ce qu'il ne maîtrise pas compte davantage : distance mal jugée, vent, longue cloche.
	const float RangeShare = Dist / FMath::Max(TroopOf(S)->Range, 1.f);
	const float LongRange = 1.f + Tuning->LongRangeSpread * RangeShare * RangeShare;
	const float Steady = bAssumeSteady ? 1.f : SteadyFactor(S);
	const float Spread = TroopOf(S)->AimSpread
		* (1.f + Spent(S) * Tuning->ExhaustedSpread)
		* (1.f - S.Experience * Tuning->ExperienceSpread)
		* (1.f - Steady * Tuning->SteadySpread)
		* (1.f + (S.ArmInjury + (S.ArmWeakTimer > 0.f ? S.ArmWeakAmount : 0.f)) * Tuning->ArmAimSpread)	// bras blessé : il tremble
		* LongRange;
	return FMath::Max(Spread, 0.05f);
}

bool UABBattleSubsystem::SolvePitch(const FABSoldier& S, float Dist, float TargetZ, bool bHigh, float& OutPitch) const
{
	const float Speed = TroopOf(S)->ProjectileSpeed;
	// Hauteur de la flèche quand elle a parcouru Dist à l'horizontale (très bas si elle n'y arrive pas).
	auto HeightAt = [&](float Pitch) -> float	// FVector est en double : on fixe le type de retour
	{
		FVector Pos(0.f, 0.f, LaunchHeight);
		FVector Vel = FRotator(Pitch, 0.f, 0.f).Vector() * Speed;
		for (float T = 0.f; T < MaxFlightTime; T += TraceStep)
		{
			const FVector Prev = Pos;
			FlightStep(Pos, Vel, Tuning->Gravity, Tuning->AirDrag, TraceStep);
			if (Pos.X >= Dist)
			{
				const float A = (Dist - Prev.X) / FMath::Max(Pos.X - Prev.X, 1.f);
				return FMath::Lerp(Prev.Z, Pos.Z, A) - TargetZ;
			}
			if (Pos.Z < -2000.f)
			{
				break;
			}
		}
		return -100000.f;
	};

	// On balaie les angles, puis on affine par dichotomie autour du passage voulu.
	float PrevPitch = -10.f;
	float PrevValue = HeightAt(PrevPitch);
	bool bAbove = PrevValue >= 0.f;
	if (bAbove && !bHigh)
	{
		OutPitch = PrevPitch;	// cible très proche ou en contrebas : tir quasi à plat
		return true;
	}
	for (float Pitch = -8.f; Pitch <= 80.f; Pitch += 2.f)
	{
		const float Value = HeightAt(Pitch);
		const bool bCrossUp = PrevValue < 0.f && Value >= 0.f;
		const bool bCrossDown = PrevValue >= 0.f && Value < 0.f;
		if ((!bHigh && bCrossUp) || (bHigh && bCrossDown))
		{
			float Lo = PrevPitch, Hi = Pitch;
			for (int32 i = 0; i < 12; ++i)
			{
				const float Mid = 0.5f * (Lo + Hi);
				const bool bMidAbove = HeightAt(Mid) >= 0.f;
				// Solution basse : on cherche le premier angle qui passe au-dessus. Haute : le dernier.
				if (bMidAbove == !bHigh) { Hi = Mid; } else { Lo = Mid; }
			}
			OutPitch = 0.5f * (Lo + Hi);
			return true;
		}
		PrevPitch = Pitch;
		PrevValue = Value;
	}
	return false;	// hors de portée
}

float UABBattleSubsystem::FlightTimeTo(const FABSoldier& S, float Dist, float Pitch) const
{
	FVector Pos(0.f, 0.f, LaunchHeight);
	FVector Vel = FRotator(Pitch, 0.f, 0.f).Vector() * TroopOf(S)->ProjectileSpeed;
	for (float T = 0.f; T < MaxFlightTime; T += TraceStep)
	{
		const float PrevX = Pos.X;
		FlightStep(Pos, Vel, Tuning->Gravity, Tuning->AirDrag, TraceStep);
		if (Pos.X >= Dist)
		{
			return T + TraceStep * (Dist - PrevX) / FMath::Max(Pos.X - PrevX, 1.f);
		}
	}
	return MaxFlightTime;
}

int32 UABBattleSubsystem::TraceFlight(const FABSoldier& S, float Yaw, float Pitch, int32 OnlyTargetId, bool& bOutShield) const
{
	bOutShield = false;
	FVector Pos(S.Position, GetGroundHeight(S.Position) + LaunchHeight);
	FVector Vel = FRotator(Pitch, Yaw, 0.f).Vector() * TroopOf(S)->ProjectileSpeed;
	for (float T = 0.f; T < MaxFlightTime; T += TraceStep)
	{
		const FVector Prev = Pos;
		FlightStep(Pos, Vel, Tuning->Gravity, Tuning->AirDrag, TraceStep);

		float BestT = 2.f;
		int32 Hit = INDEX_NONE;
		bool bShield = false;
		auto Test = [&](const FABSoldier& O)
		{
			float HitT;
			if (SegmentHitsShield(Prev, Pos, O, HitT) && HitT < BestT) { BestT = HitT; Hit = O.Id; bShield = true; }
			if (SegmentHitsBody(Prev, Pos, O, HitT) && HitT < BestT) { BestT = HitT; Hit = O.Id; bShield = false; }
		};
		if (OnlyTargetId != INDEX_NONE)
		{
			Test(Soldiers[OnlyTargetId]);
		}
		else
		{
			const FVector2D Mid((Prev.X + Pos.X) * 0.5f, (Prev.Y + Pos.Y) * 0.5f);
			const float Reach = FVector::Dist(Prev, Pos) * 0.5f + 150.f;
			FABNearList Near3135;
			GatherNear(Mid, Reach, Near3135);
			for (const int32 NearId : Near3135)
			{
				const FABSoldier& O = Soldiers[NearId];
				if (O.Id != S.Id && O.IsAlive() && O.Act != EABSoldierAct::Gone && FVector2D::Distance(O.Position, Mid) < Reach)
				{
					Test(O);
				}
			}
		}
		// Un pavois ennemi debout sur le trajet arrête la flèche avant.
		float PaviseT;
		if (SegmentHitsPavise(Prev, Pos, S.Team, PaviseT) != INDEX_NONE && PaviseT < BestT)
		{
			return INDEX_NONE;
		}
		if (Hit != INDEX_NONE)
		{
			bOutShield = bShield;
			return Hit;
		}
		if (Pos.Z <= GetGroundHeight(FVector2D(Pos.X, Pos.Y)))
		{
			return INDEX_NONE;
		}
	}
	return INDEX_NONE;
}

float UABBattleSubsystem::EstimateHitChance(const FABSoldier& S, const FABSoldier& Target) const
{
	// L'archer se figure ses chances : il « tire en pensée » quelques flèches réparties dans son cône
	// (comme s'il était posé) et compte celles qui toucheraient sa cible.
	const float Dist = FVector2D::Distance(S.Position, Target.Position);
	float Pitch;
	// La hauteur visée est comptée depuis le niveau du sol sous le tireur.
	const float TargetRise = GetGroundHeight(Target.Position) - GetGroundHeight(S.Position);
	if (!SolvePitch(S, Dist, TargetRise + BodyHeight(Target) * 0.6f, false, Pitch))
	{
		return 0.f;
	}
	const float Yaw = YawFromDir(Target.Position - S.Position);
	const float Spread = AimSpread(S, /*bAssumeSteady*/ true, Dist);

	// Le centre, puis deux couronnes de 8 points (à 1 et 2 écarts types) : une approximation de la loi normale.
	float Chance = 0.f;
	auto Try = [&](float DYaw, float DPitch, float Weight)
	{
		bool bShield;
		if (TraceFlight(S, Yaw + DYaw * Spread, Pitch + DPitch * Spread, Target.Id, bShield) == Target.Id && !bShield)
		{
			Chance += Weight;
		}
	};
	Try(0.f, 0.f, 0.2f);
	for (int32 k = 0; k < 8; ++k)
	{
		const float A = k * PI / 4.f;
		Try(FMath::Cos(A), FMath::Sin(A), 0.06f);
		Try(2.f * FMath::Cos(A), 2.f * FMath::Sin(A), 0.04f);
	}

	// Une cible qui bouge pendant le vol de la flèche n'est plus là où il vise. Ce qui compte surtout, c'est le
	// déplacement de côté (en travers de la ligne de tir) ; celui dans l'axe pèse moins (RadialMoveWeight).
	// Passé MaxLateralSpeed de côté, la cible ne l'intéresse presque plus (× FastTargetFactor).
	const FVector2D Vel = (Target.Position - Target.PrevPosition) / StepSeconds;
	const FVector2D Axis = (Target.Position - S.Position).GetSafeNormal();
	const float Radial = FMath::Abs(FVector2D::DotProduct(Vel, Axis));
	const float Lateral = FMath::Abs(Vel.X * Axis.Y - Vel.Y * Axis.X);
	const float FlightTime = FlightTimeTo(S, Dist, Pitch);
	const float Error = FMath::Max(Tuning->MoveErrorDistance, 1.f);
	const float LatMiss = Lateral * FlightTime / Error;
	const float RadMiss = Radial * FlightTime * Tuning->RadialMoveWeight / Error;
	Chance /= 1.f + LatMiss * LatMiss + RadMiss * RadMiss;
	if (Lateral > Tuning->MaxLateralSpeed)
	{
		Chance *= Tuning->FastTargetFactor;
	}
	return Chance;
}

bool UABBattleSubsystem::Launch(FABSoldier& S, const FABSoldier& Target)
{
	const UABTroopData* Troop = TroopOf(S);

	// Il vise la cible là où elle est (pas de visée anticipée : une cible qui file lui fait rater sa flèche,
	// c'est pourquoi il préfère les cibles lentes, voir EstimateHitChance).
	// Sa troupe a corrigé ses derniers tirs d'après l'endroit où retombaient ses flèches (portée et direction).
	const FABSquadState& Squad = Squads[S.SquadId];
	const float Dist = FMath::Max(static_cast<float>(FVector2D::Distance(S.Position, Target.Position)) + Squad.RangeBias, 100.f);
	const float Yaw = YawFromDir(Target.Position - S.Position) + Squad.YawBias;
	// La hauteur visée est comptée depuis le niveau du sol sous le tireur.
	const float TargetZ = GetGroundHeight(Target.Position) - GetGroundHeight(S.Position) + BodyHeight(Target) * 0.6f;

	// Tir le plus à plat possible ; si des camarades sont sur la trajectoire, en cloche par-dessus eux.
	auto IsBlockedByFriend = [&](float Pitch)
	{
		bool bShield;
		const int32 Hit = TraceFlight(S, Yaw, Pitch, INDEX_NONE, bShield);
		return Soldiers.IsValidIndex(Hit) && Soldiers[Hit].Team == S.Team;
	};
	float Pitch;
	if (!SolvePitch(S, Dist, TargetZ, false, Pitch))
	{
		return false;
	}
	if (IsBlockedByFriend(Pitch))
	{
		if (!SolvePitch(S, Dist, TargetZ, true, Pitch) || IsBlockedByFriend(Pitch))
		{
			return false;
		}
	}

	// Le cône de précision : l'erreur du tir, d'autant plus grande qu'il est tendu, peu expérimenté ou pas posé.
	const float Spread = AimSpread(S, /*bAssumeSteady*/ false, Dist);
	const float FinalYaw = Yaw + Gaussian(Rng) * Spread;
	const float FinalPitch = Pitch + Gaussian(Rng) * Spread;

	FABProjectile P;
	P.Position = FVector(S.Position, GetGroundHeight(S.Position) + LaunchHeight);
	P.PrevPosition = P.Position;
	P.Velocity = FRotator(FinalPitch, FinalYaw, 0.f).Vector() * Troop->ProjectileSpeed;
	P.Mass = Troop->ProjectileMass;
	P.ShooterId = S.Id;
	P.ShooterSquadId = S.SquadId;
	P.Team = S.Team;
	P.Origin = S.Position;
	P.AimPoint = Target.Position;
	P.bHasAim = true;
	Projectiles.Add(P);
	return true;
}

void UABBattleSubsystem::UpdateProjectiles(float Dt)
{
	DecayInfluence(Dt);
	constexpr int32 SubSteps = 4;
	const float SubDt = Dt / SubSteps;

	for (FABProjectile& P : Projectiles)
	{
		P.PrevPosition = P.Position;
		if (!P.bFlying)
		{
			P.PlantedTime += Dt;
			if (Soldiers.IsValidIndex(P.StuckInId))
			{
				const FABSoldier& Holder = Soldiers[P.StuckInId];
				if (Holder.IsFallen())
				{
					// Le soldat est tombé : la flèche tombe avec lui.
					const FVector2D Fell = Holder.Position + FVector2D(P.StuckOffset.X, P.StuckOffset.Y);
					P.Position = FVector(Fell, GetGroundHeight(Fell) + FMath::Min(P.StuckOffset.Z, 30.f));
					P.StuckInId = INDEX_NONE;
				}
				else
				{
					P.Position = FVector(Holder.Position, GetGroundHeight(Holder.Position)) + P.StuckOffset;
				}
			}
			continue;
		}

		P.Age += Dt;
		for (int32 Sub = 0; Sub < SubSteps && P.bFlying; ++Sub)
		{
			const FVector From = P.Position;
			FVector To = P.Position;
			FVector Vel = P.Velocity;
			FlightStep(To, Vel, Tuning->Gravity, Tuning->AirDrag, SubDt);

			// Le premier obstacle rencontré : bouclier ou corps, ami ou ennemi.
			float BestT = 2.f;
			FABSoldier* Hit = nullptr;
			bool bShield = false;
			const FVector2D Mid((From.X + To.X) * 0.5f, (From.Y + To.Y) * 0.5f);
			const float Reach = FVector::Dist(From, To) * 0.5f + 150.f;
			FABNearList Near3302;
			GatherNear(Mid, Reach, Near3302);
			for (const int32 NearId : Near3302)
			{
				FABSoldier& O = Soldiers[NearId];
				if (!O.IsAlive() || O.Act == EABSoldierAct::Gone || (O.Id == P.ShooterId && P.Age < 0.5f)
					|| FVector2D::Distance(O.Position, Mid) > Reach)
				{
					continue;
				}
				float HitT;
				if (SegmentHitsShield(From, To, O, HitT) && HitT < BestT) { BestT = HitT; Hit = &O; bShield = true; }
				if (SegmentHitsBody(From, To, O, HitT) && HitT < BestT) { BestT = HitT; Hit = &O; bShield = false; }
			}
			float GroundT = 2.f;
			// Le sol est sous la flèche tant que son altitude reste au-dessus de celle du terrain.
			const float GroundFrom = GetGroundHeight(FVector2D(From.X, From.Y));
			const float GroundTo = GetGroundHeight(FVector2D(To.X, To.Y));
			if (To.Z <= GroundTo)
			{
				const float AboveFrom = From.Z - GroundFrom;
				GroundT = FMath::Clamp(AboveFrom / FMath::Max(AboveFrom - (To.Z - GroundTo), KINDA_SMALL_NUMBER), 0.f, 1.f);
			}
			// Un tronc d'arbre sur le trajet, ou du feuillage qui arrête la flèche (tirage de la simulation).
			float TreeT = 2.f;
			if (Terrain)
			{
				if (!Terrain->SegmentHitsTree(From, To, TreeT))
				{
					TreeT = 2.f;
					const float StopChance = Terrain->ArrowStopChance(From, To);
					if (StopChance > 0.f && Rng.FRand() < StopChance)
					{
						TreeT = 0.5f;
					}
				}
			}
			if (TreeT <= 1.f && TreeT <= GroundT && (!Hit || TreeT < BestT))
			{
				float PaviseCheckT = 2.f;
				const int32 PaviseFirst = SegmentHitsPavise(From, To, P.Team, PaviseCheckT);
				if (PaviseFirst == INDEX_NONE || PaviseCheckT > TreeT)
				{
					P.Position = From + (To - From) * TreeT;
					P.Velocity = Vel;
					P.bFlying = false;
					ProjectileImpact(P, nullptr);
					continue;
				}
			}
			// Un pavois debout (d'un autre camp) sur le trajet : la flèche s'y plante.
			float PaviseT = 2.f;
			const int32 PaviseHit = SegmentHitsPavise(From, To, P.Team, PaviseT);
			if (PaviseHit != INDEX_NONE && PaviseT <= GroundT && (!Hit || PaviseT < BestT))
			{
				P.Position = From + (To - From) * PaviseT;
				P.Velocity = Vel;
				P.bFlying = false;
				FABPavise& Pav = Pavises[PaviseHit];
				Pav.Solidity -= Tuning->ArrowShieldWear;
				if (Pav.Solidity <= 0.f)
				{
					Pav.bStanding = false;	// brisé : il ne protège plus
					UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un pavois (camp %d) est brisé"), BattleTime, Pav.Team);
				}
				ProjectileImpact(P, nullptr);
				continue;
			}

			if (Hit && BestT <= GroundT)
			{
				P.Position = From + (To - From) * BestT;
				P.Velocity = Vel;
				P.bFlying = false;
				P.StuckInId = Hit->Id;
				P.StuckOffset = P.Position - FVector(Hit->Position, GetGroundHeight(Hit->Position));
				if (bShield)
				{
					// Planté dans le bouclier : il s'use un peu.
					Hit->ShieldSolidity -= Tuning->ArrowShieldWear;
					if (Hit->ShieldSolidity <= 0.f)
					{
						Hit->Shield = EABShieldType::None;
						Hit->bShieldUp = false;
						Hit->Weight = ABEquipment::Weight(*Hit);
						P.StuckInId = INDEX_NONE;	// la flèche tombe avec le bouclier
						UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Le bouclier du soldat %d casse sous les flèches"), BattleTime, Hit->Id);
					}
				}
				ProjectileImpact(P, bShield ? nullptr : Hit);
			}
			else if (GroundT <= 1.f)
			{
				P.Position = From + (To - From) * GroundT;
				P.Position.Z = GetGroundHeight(FVector2D(P.Position.X, P.Position.Y));
				P.Velocity = Vel;
				P.bFlying = false;
				ProjectileImpact(P, nullptr);
			}
			else
			{
				P.Position = To;
				P.Velocity = Vel;
			}
		}
		if (P.bFlying && P.Age > MaxFlightTime)
		{
			P.bFlying = false;
		}
	}

	// Les flèches plantées finissent par disparaître de l'affichage, et celles des soldats partis aussi.
	Projectiles.RemoveAll([this](const FABProjectile& P)
	{
		if (P.bFlying)
		{
			return false;
		}
		const bool bHolderGone = Soldiers.IsValidIndex(P.StuckInId) && Soldiers[P.StuckInId].Act == EABSoldierAct::Gone;
		return bHolderGone || P.PlantedTime > Tuning->PlantedLifetime;
	});
}

void UABBattleSubsystem::ProjectileImpact(FABProjectile& P, FABSoldier* Victim)
{
	// Les flèches qui tombent autour épuisent les nerfs, et font lever les boucliers.
	const FVector2D Where(P.Position.X, P.Position.Y);
	Stamp(EABInfluenceEvent::ArrowImpact, Where, P.Team);
	FABNearList Near3395;
	GatherNear(Where, Tuning->ArrowNearRadius, Near3395);
	for (const int32 NearId : Near3395)
	{
		FABSoldier& O = Soldiers[NearId];
		if (O.IsAlive() && FVector2D::Distance(O.Position, Where) < Tuning->ArrowNearRadius)
		{
			Exhaust(O, Tuning->ArrowNearExhaustion);
			O.ArrowAlertTimer = Tuning->ShieldAlertTime;
		}
	}

	// Le tireur voit s'il a touché un ennemi : sinon (sol, bouclier, pavois, camarade) il compte une ratée de plus.
	if (Soldiers.IsValidIndex(P.ShooterId))
	{
		FABSoldier& Shooter = Soldiers[P.ShooterId];
		Shooter.MissStreak = (Victim && Victim->Team != P.Team) ? 0 : Shooter.MissStreak + 1;
	}

	// Sa troupe regarde où la flèche est retombée par rapport à la cible visée : près (ou ennemi touché), le tir est bon ;
	// sinon elle corrige les suivants de AimGain de l'erreur (trop long ou trop court, trop à gauche ou à droite).
	if (P.bHasAim && Squads.IsValidIndex(P.ShooterSquadId))
	{
		FABSquadState& Squad = Squads[P.ShooterSquadId];
		const FVector2D ToAim = P.AimPoint - P.Origin;
		const float AimDist = FMath::Max(static_cast<float>(ToAim.Size()), 100.f);
		const FVector2D Dir = ToAim / AimDist;
		const FVector2D Delta = Where - P.AimPoint;
		const float Along = FVector2D::DotProduct(Delta, Dir);
		const float Lateral = Dir.X * Delta.Y - Dir.Y * Delta.X;
		const bool bGood = (Victim && Victim->Team != P.Team) || (FMath::Abs(Along) < Tuning->AimTolerance && FMath::Abs(Lateral) < Tuning->AimTolerance);
		Squad.HitRate = FMath::Lerp(Squad.HitRate, bGood ? 1.f : 0.f, Tuning->HitRateSmoothing);
		if (!bGood)
		{
			Squad.RangeBias = FMath::Clamp(Squad.RangeBias - Tuning->AimGain * Along, -Tuning->MaxRangeBias, Tuning->MaxRangeBias);
			Squad.YawBias = FMath::Clamp(Squad.YawBias - Tuning->AimGain * FMath::RadiansToDegrees(FMath::Atan2(Lateral, AimDist)), -Tuning->MaxYawBias, Tuning->MaxYawBias);
		}
	}

	bool bWounded = false;
	if (Victim && Victim->IsAlive())
	{
		// Score de blessure selon le poids et la vitesse à l'impact (énergie, en joules) : le tirage 0-100 est multiplié
		// par énergie / ArrowReferenceEnergy (au plus ArrowMaxFactor). Puis l'armure de la zone, comme pour un coup.
		const float SpeedMs = P.Velocity.Size() / 100.f;
		const float Energy = 0.5f * P.Mass * SpeedMs * SpeedMs;
		FABHit Hit;
		Hit.RollScale = FMath::Min(Energy / FMath::Max(Tuning->ArrowReferenceEnergy, 1.f), Tuning->ArrowMaxFactor);
		Hit.From = P.Origin;
		Hit.bArrow = true;
		Hit.bUnseen = !CanSee(*Victim, P.Origin, /*bWithSense*/ false);
		// La zone dépend de la hauteur où la flèche entre dans le corps.
		const float Rel = (P.Position.Z - GetGroundHeight(Victim->Position)) / FMath::Max(BodyHeight(*Victim), 1.f);
		if (Rel >= Tuning->HeadHeight) { Hit.Zone = EABBodyZone::Head; }
		else if (Rel < Tuning->LegsHeight) { Hit.Zone = EABBodyZone::Legs; }
		else { Hit.Zone = Rng.FRand() < Tuning->ArrowArmsShare ? EABBodyZone::Arms : EABBodyZone::Torso; }
		bWounded = ApplyDamage(*Victim, Hit);
	}
	OnArrow.Broadcast(P.ShooterId, Victim ? Victim->Id : INDEX_NONE, bWounded);
}

// =====================================================================
// Outils
// =====================================================================

void UABBattleSubsystem::UpdateNeutral(float Dt)
{
	if (!bRunning)
	{
		return;
	}
	const bool bEnabled = Tuning->bUseNeutralState && CVarNeutral.GetValueOnAnyThread() != 0;
	++NeutralStepCounter;

	// 1. Qui est loin de tout ennemi ?
	for (FABSquadState& Squad : Squads)
	{
		const bool bWasNeutral = Squad.bNeutral;
		// Chaque troupe ne refait ce test (coûteux : tous les soldats autour) qu'un pas sur trois, en quinconce ; entre-temps elle garde son état.
		if (bEnabled && Squad.Troop && Squad.InRanks > 0 && ((Squad.Id + NeutralStepCounter) % (Squad.bNeutral ? 6 : 3)) != 0)
		{
			continue;
		}
		Squad.bNeutral = false;
		if (!bEnabled || !Squad.Troop || Squad.InRanks <= 0)
		{
			continue;
		}
		// Le rayon de la troupe, et des flèches qui tombent autour ?
		float SquadRadius = 0.f;
		bool bUnderFire = false;
		for (int32 Id : Squad.Members)
		{
			const FABSoldier& S = Soldiers[Id];
			if (!S.IsAlive() || S.Act == EABSoldierAct::Flee)
			{
				continue;
			}
			SquadRadius = FMath::Max(SquadRadius, static_cast<float>(FVector2D::Distance(S.Position, Squad.Centroid)));
			bUnderFire |= S.ArrowAlertTimer > 0.f;
		}
		if (bUnderFire)
		{
			continue;
		}
		// Un tireur garde sa propre logique dès qu'un ennemi est à sa portée.
		const float Radius = FMath::Max(Tuning->NeutralRadius, Squad.Troop->Range * 1.1f) + SquadRadius;
		bool bEnemyNear = false;
		FABNearList Near;
		GatherNear(Squad.Centroid, Radius, Near);
		for (const int32 NearId : Near)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team != Squad.Team && O.IsActive() && FVector2D::Distance(O.Position, Squad.Centroid) < Radius)
			{
				bEnemyNear = true;
				break;
			}
		}
		Squad.bNeutral = !bEnemyNear;
		if (Squad.bNeutral && !bWasNeutral)
		{
			Squad.NeutralTimer = 0.f;	// il choisit un but tout de suite
		}
	}

	// 2. Des gardes d'archers ne s'endorment pas tant que leurs archers sont au combat.
	for (FABSquadState& Squad : Squads)
	{
		if (Squad.bNeutral && ((Squads.IsValidIndex(Squad.GuardedSquadId) && !Squads[Squad.GuardedSquadId].bNeutral) || Squad.ReplaceTimer >= 0.f))
		{
			Squad.bNeutral = false;	// des gardes suivent leurs archers ; une troupe sans officier se regroupe, elle ne marche pas
		}
	}

	// 3. Le but de la marche : l'officier (ou à défaut le premier soldat debout) le revoit de temps en temps.
	for (FABSquadState& Squad : Squads)
	{
		if (!Squad.bNeutral)
		{
			continue;
		}
		if (Squads.IsValidIndex(Squad.GuardedSquadId))
		{
			// Des gardes suivent leurs archers, entre eux et l'ennemi.
			Squad.NeutralGoal = Squads[Squad.GuardedSquadId].Centroid + Squad.ThreatDir * Tuning->GuardOffset;
			continue;
		}
		Squad.NeutralTimer -= Dt;
		if (Squad.NeutralTimer > 0.f)
		{
			continue;
		}
		Squad.NeutralTimer = Tuning->NeutralThinkInterval;
		const FABSoldier* Leader = Soldiers.IsValidIndex(Squad.OfficerId) && Soldiers[Squad.OfficerId].IsActive() ? &Soldiers[Squad.OfficerId] : nullptr;
		for (int32 i = 0; !Leader && i < Squad.Members.Num(); ++i)
		{
			if (Soldiers[Squad.Members[i]].IsActive())
			{
				Leader = &Soldiers[Squad.Members[i]];
			}
		}
		Squad.NeutralGoal = Leader ? ViableGoal(*Leader) : Squad.Centroid;
		// Hors combat, on prend la route quand elle fait gagner du temps (relief, falaises, sols lents).
		FVector2D RoadPoint;
		if (Terrain && Squad.Troop && FVector2D::Distance(Squad.NeutralGoal, Squad.Centroid) > 1500.f
			&& Terrain->RoadWaypoint(Squad.Centroid, Squad.NeutralGoal, Squad.Troop->bMounted, RoadPoint))
		{
			Squad.NeutralGoal = RoadPoint;
		}
	}
}

bool UABBattleSubsystem::FollowsNeutralSquad(const FABSoldier& S) const
{
	if (!Squads[S.SquadId].bNeutral)
	{
		return false;
	}
	// Les fuyards, ceux qui se bandent ou sont à terre gardent leur propre logique.
	switch (S.Act)
	{
	case EABSoldierAct::Hold:
	case EABSoldierAct::Advance:
	case EABSoldierAct::Engage:
	case EABSoldierAct::Fight:
	case EABSoldierAct::Shoot:
	case EABSoldierAct::FallBack:
		return true;
	default:
		return false;
	}
}

void UABBattleSubsystem::ApplyNeutral(FABSoldier& S)
{
	// La troupe marche en bloc : chacun garde sa place par rapport au centre et avance au pas vers le but.
	const FABSquadState& Squad = Squads[S.SquadId];
	S.Act = EABSoldierAct::Advance;
	S.Goal = Squad.NeutralGoal + (S.Position - Squad.Centroid);
	S.TargetId = INDEX_NONE;
	S.bRun = false;
	S.bBackward = false;
	S.bHasFaceYaw = false;
	S.bBraced = false;
	S.bCharging = false;
	S.bShieldUp = false;
	S.bPosted = false;
	S.PauseTimer = 0.f;
	S.Threat = 0.f;
	S.NearestSeenEnemy = INDEX_NONE;
	S.NearestSeenEnemyDist = 0.f;
	if (HasSpear(S) && S.bSpearLowered)
	{
		SetSpearLowered(S, false);	// on marche lance levée
	}
}

void UABBattleSubsystem::UpdateSquads()
{
	for (FABSquadState& Squad : Squads)
	{
		FVector2D Sum = FVector2D::ZeroVector;
		FVector2D FighterSum = FVector2D::ZeroVector;
		float ExhaustionSum = 0.f;
		Squad.InRanks = 0;
		Squad.FightersInRanks = 0;
		Squad.Fleeing = 0;
		Squad.Dead = 0;
		for (int32 Id : Squad.Members)
		{
			const FABSoldier& S = Soldiers[Id];
			if (S.IsFallen()) { ++Squad.Dead; continue; }	// morts et hors de combat
			if (S.Act == EABSoldierAct::Gone) { continue; }
			if (S.Act == EABSoldierAct::Flee) { ++Squad.Fleeing; continue; }
			++Squad.InRanks;
			Sum += S.Position;
			if (S.Place == EABPlace::Fighter)
			{
				++Squad.FightersInRanks;
				FighterSum += S.Position;
			}
			ExhaustionSum += S.Exhaustion;
		}
		if (Squad.InRanks > 0)
		{
			// Le centre des combattants : l'officier se place par rapport à lui.
			Squad.Centroid = Squad.FightersInRanks > 0 ? FighterSum / Squad.FightersInRanks : Sum / Squad.InRanks;
			Squad.AverageExhaustion = ExhaustionSum / Squad.InRanks;
		}
	}

	// Gardes des archers : d'où vient la menace ? L'ennemi debout le plus proche des archers que voit
	// l'un des gardes ou des archers, les cavaliers d'abord (leur distance compte × GuardRiderPriority) : les gardes
	// se mettent entre eux et les archers, archers dans le dos. La direction tourne doucement pour ne pas faire danser
	// la troupe, plus vite face à des cavaliers (GuardTurnRider).
	if (!bRunning)
	{
		return;
	}
	if ((GuardStepCounter++ % 4) != 0)
	{
		return;
	}
	for (FABSquadState& Squad : Squads)
	{
		if (!Squads.IsValidIndex(Squad.GuardedSquadId))
		{
			continue;
		}
		const FABSquadState& Guarded = Squads[Squad.GuardedSquadId];
		const FVector2D Center = Guarded.InRanks > 0 ? Guarded.Centroid : Squad.Centroid;
		auto SeenBy = [this](const FABSquadState& Watchers, const FVector2D& Point)
		{
			for (int32 Id : Watchers.Members)
			{
				if (Soldiers[Id].IsActive() && CanSee(Soldiers[Id], Point))
				{
					return true;
				}
			}
			return false;
		};
		FVector2D Dir = TeamForward[Squad.Team];
		bool bRider = false;
		// Seul compte ce que voit un garde ou un archer : on ne cherche pas plus loin que leur vue.
		float WatchRadius = 0.f;
		for (const FABSquadState* Watchers : { static_cast<const FABSquadState*>(&Squad), &Guarded })
		{
			for (int32 Id : Watchers->Members)
			{
				if (Soldiers[Id].IsActive())
				{
					WatchRadius = FMath::Max(WatchRadius, static_cast<float>(FVector2D::Distance(Soldiers[Id].Position, Center)) + SightRadius(Soldiers[Id]));
				}
			}
		}
		// Les ennemis du plus proche au plus loin : le premier qu'un des gardes ou archers voit est le bon (les tests de vue,
		// avec relief et forêt, coûtent cher : on ne teste plus tout le monde).
		FABNearList Near3501;
		GatherNear(Center, WatchRadius, Near3501);
		TArray<TPair<float, int32>> Candidates;
		Candidates.Reserve(Near3501.Num());
		for (const int32 NearId : Near3501)
		{
			const FABSoldier& O = Soldiers[NearId];
			if (O.Team != Squad.Team && O.IsActive())
			{
				Candidates.Emplace(static_cast<float>(FVector2D::Distance(O.Position, Center)) * (IsMounted(O) ? Tuning->GuardRiderPriority : 1.f), NearId);
			}
		}
		Candidates.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key || (A.Key == B.Key && A.Value < B.Value); });
		const int32 MaxTests = FMath::Min(Candidates.Num(), 12);	// les plus proches suffisent
		for (int32 Ci = 0; Ci < MaxTests; ++Ci)
		{
			const FABSoldier& O = Soldiers[Candidates[Ci].Value];
			if (SeenBy(Squad, O.Position) || SeenBy(Guarded, O.Position))
			{
				Dir = (O.Position - Center).GetSafeNormal();
				bRider = IsMounted(O);
				break;
			}
		}
		// Mis à jour un pas sur quatre : la rotation douce est rattrapée d'autant.
		const float Turn = 1.f - FMath::Pow(1.f - (bRider ? Tuning->GuardTurnRider : 0.1f), 4.f);
		const FVector2D Smoothed = (Squad.ThreatDir * (1.f - Turn) + Dir * Turn).GetSafeNormal();
		Squad.ThreatDir = Smoothed.IsNearlyZero() ? Dir : Smoothed;
	}
}

void UABBattleSubsystem::CheckEnd()
{
	// Déroute ou anéantissement : un camp a perdu s'il n'a plus aucun soldat qui tient,
	// ou si au moins RoutFraction de ses survivants sont en fuite (ou ont quitté le terrain).
	int32 Survivors[2] = { 0, 0 };
	int32 Fled[2] = { 0, 0 };
	for (const FABSoldier& S : Soldiers)
	{
		if (S.IsFallen())
		{
			continue;
		}
		++Survivors[S.Team];
		if (S.Act == EABSoldierAct::Flee || S.Act == EABSoldierAct::Gone)
		{
			++Fled[S.Team];
		}
	}
	bool bStanding[2];
	for (int32 Team = 0; Team < 2; ++Team)
	{
		const int32 Holding = Survivors[Team] - Fled[Team];
		bStanding[Team] = Holding > 0 && Fled[Team] < Tuning->RoutFraction * Survivors[Team];
	}
	if (bStanding[0] && bStanding[1])
	{
		return;
	}

	bOver = true;
	Winner = bStanding[0] ? 0 : (bStanding[1] ? 1 : INDEX_NONE);
	UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] Fin de la bataille. Vainqueur : %s"), BattleTime,
		Winner == 0 ? TEXT("bleus") : (Winner == 1 ? TEXT("rouges") : TEXT("aucun")));
	// La simulation continue : les fuyards quittent le terrain, les vainqueurs restent sur place.
	OnBattleEnded.Broadcast(Winner);
}

bool UABBattleSubsystem::IsRanged(const FABSoldier& S) const
{
	const UABTroopData* Troop = TroopOf(S);
	return Troop && Troop->Range > 0.f && S.Ammo > 0;
}

bool UABBattleSubsystem::IsMounted(const FABSoldier& S) const
{
	const UABTroopData* Troop = TroopOf(S);
	return Troop && Troop->bMounted;
}

bool UABBattleSubsystem::HasSpear(const FABSoldier& S) const
{
	return S.WeaponSize == EABWeaponSize::Spear && !IsMounted(S);
}

void UABBattleSubsystem::DrawSidearm(FABSoldier& S)
{
	S.WeaponSize = S.SidearmSize;
	S.WeaponHead = S.SidearmHead;
	S.bSidearm = true;
	S.bBraced = false;
	S.bSpearLowered = false;
	S.TooCloseTimer = 0.f;
	S.AttackTimer = FMath::Max(S.AttackTimer, 0.5f);	// le temps de dégainer
	UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un lancier (camp %d) lâche sa lance pour son arme secondaire (%s)"),
		BattleTime, S.Team, ABEquipment::Size(S.WeaponSize).Name);
}

void UABBattleSubsystem::SetSpearLowered(FABSoldier& S, bool bLowered) const
{
	if (S.bSpearLowered != bLowered)
	{
		S.bSpearLowered = bLowered;
		S.SpearSwitchTimer = Tuning->SpearSwitchTime;
	}
}

float UABBattleSubsystem::ThreatAt(const FVector2D& Point, int32 Team) const
{
	// Chaque soldat actif du camp Team projette autour de lui un cercle de menace : un poids selon son arme et son état,
	// sur un rayon = rayon de base + allonge + ce qu'il peut parcourir en ThreatReactTime secondes. Elle décroît
	// linéairement avec la distance ; celles des alliés s'additionnent.
	float Sum = 0.f;
	FABNearList Near3603;
	GatherNear(Point, ThreatRadiusMax, Near3603);
	for (const int32 NearId : Near3603)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team != Team || !O.IsActive() || O.Act == EABSoldierAct::Flee || O.KnockdownTimer > 0.f)
		{
			continue;
		}
		const UABTroopData* Troop = TroopOf(O);
		float Weight = Tuning->ThreatFoot;
		float Base = Tuning->ThreatFootRadius;
		float Speed = Troop->RunSpeed;
		if (IsMounted(O))
		{
			Weight = Tuning->ThreatRider;
			Base = Tuning->ThreatRiderRadius;
		}
		else if (IsRanged(O))
		{
			Weight = Tuning->ThreatArcher;
			Base = Tuning->ThreatArcherRadius;
			Speed = Troop->WalkSpeed;
		}
		else if (HasSpear(O) && O.bSpearLowered)
		{
			// Lance couchée : forte et large, surtout vers l'avant ; mais il se déplace lentement.
			Weight = Tuning->ThreatSpearLowered * (IsInFront(O, Point) ? 1.f : Tuning->ThreatSpearBack);
			Base = Tuning->ThreatSpearRadius;
			Speed = Troop->WalkSpeed * Tuning->SpearLoweredSpeed;
		}
		else if (HasSpear(O))
		{
			// Lance levée : il doit d'abord la coucher.
			Weight = Tuning->ThreatSpearRaised;
			Speed = Troop->WalkSpeed;
		}
		const float Radius = Base + ReachOf(O) + Speed * Tuning->ThreatReactTime;
		const float D = FVector2D::Distance(O.Position, Point);
		if (D < Radius)
		{
			Sum += Weight * (1.f - D / Radius);
		}
	}
	return Sum;
}

// =====================================================================
// Chaleur : la carte de menace et ceux qui la lisent
// =====================================================================

void UABBattleSubsystem::BuildHeat()
{
	if (!Tuning->bUseHeat || GridW == 0)
	{
		HeatW = 0;
		return;
	}
	// Recalculée seulement tous les HeatRefreshSteps pas (déterministe : le compteur est remis à zéro avec la bataille).
	const bool bRefresh = (HeatStepCounter++ % FMath::Max(Tuning->HeatRefreshSteps, 1)) == 0;
	if (!bRefresh && HeatW > 0)
	{
		return;
	}

	double HeatMarkStart = FPlatformTime::Seconds();
	auto MarkHeat = [this, &HeatMarkStart](int32 Index)
	{
		const double Now = FPlatformTime::Seconds();
		HeatSubMs[Index] = HeatSubMs[Index] <= 0.f ? static_cast<float>((Now - HeatMarkStart) * 1000.0) : FMath::Lerp(HeatSubMs[Index], static_cast<float>((Now - HeatMarkStart) * 1000.0), 0.1f);
		HeatMarkStart = Now;
	};
	// Le rectangle des soldats (celui de la grille spatiale) plus la plus grande menace possible autour.
	const float Margin = ThreatRadiusMax + 200.f;
	HeatOrigin = GridOrigin - FVector2D(Margin, Margin);
	const FVector2D Extent(GridW * GridCell + 2.f * Margin, GridH * GridCell + 2.f * Margin);
	HeatCellSize = FMath::Max(Tuning->HeatCellSizeCm, 50.f);
	while ((Extent.X / HeatCellSize + 1.f) * (Extent.Y / HeatCellSize + 1.f) > 250000.f)
	{
		HeatCellSize *= 2.f;
	}
	HeatW = FMath::CeilToInt32(Extent.X / HeatCellSize / HeatBlobFactor) * HeatBlobFactor;
	HeatH = FMath::CeilToInt32(Extent.Y / HeatCellSize / HeatBlobFactor) * HeatBlobFactor;
	for (int32 Team = 0; Team < 2; ++Team)
	{
		HeatFine[Team].Reset();
		HeatFine[Team].SetNumZeroed(HeatW * HeatH);
	}

	RecountShieldBearers();

	// Brouillard : une troupe ennemie est connue d'un camp si un des siens en a vu un soldat récemment.
	if (BattleTime < FogLastTime || SquadSeen[0].Num() != Squads.Num())
	{
		for (int32 T = 0; T < 2; ++T)
		{
			SquadSeen[T].Init(-1e9, Squads.Num());
			SquadSeenPos[T].Init(FVector2D::ZeroVector, Squads.Num());
			FogExplored[T].Reset();
		}
	}
	FogLastTime = BattleTime;
	for (const FABSoldier& Viewer : Soldiers)
	{
		if (Viewer.IsActive() && Soldiers.IsValidIndex(Viewer.NearestSeenEnemy))
		{
			const int32 SeenSquad = Soldiers[Viewer.NearestSeenEnemy].SquadId;
			SquadSeen[Viewer.Team & 1][SeenSquad] = BattleTime;
			SquadSeenPos[Viewer.Team & 1][SeenSquad] = Squads[SeenSquad].Centroid;
		}
	}
	UpdateFogMap();
	MarkHeat(0);
	const int32 FogW = HeatW / HeatBlobFactor;
	const int32 FogH = HeatH / HeatBlobFactor;
	TArray<float> WeightAll[2];
	TArray<float> WeightKnown[2];
	for (int32 Team = 0; Team < 2; ++Team)
	{
		WeightAll[Team].SetNumZeroed(FogW * FogH);
		WeightKnown[Team].SetNumZeroed(FogW * FogH);
	}

	for (const FABSoldier& O : Soldiers)
	{
		if (!O.IsActive() || O.Act == EABSoldierAct::Flee || O.KnockdownTimer > 0.f)
		{
			continue;
		}
		{
			const int32 BX = FMath::Clamp(FMath::FloorToInt32((O.Position.X - HeatOrigin.X) / (HeatCellSize * HeatBlobFactor)), 0, FogW - 1);
			const int32 BY = FMath::Clamp(FMath::FloorToInt32((O.Position.Y - HeatOrigin.Y) / (HeatCellSize * HeatBlobFactor)), 0, FogH - 1);
			WeightAll[O.Team & 1][BY * FogW + BX] += 1.f;
			if (BattleTime - SquadSeen[1 - (O.Team & 1)][O.SquadId] < Tuning->FogMemory)
			{
				WeightKnown[O.Team & 1][BY * FogW + BX] += 1.f;
			}
		}
		if (O.bCharging && IsMounted(O))
		{
			Stamp(EABInfluenceEvent::ChargeStep, O.Position, O.Team);
		}
		const UABTroopData* Troop = TroopOf(O);
		float Weight = Tuning->ThreatFoot;
		float Base = Tuning->ThreatFootRadius;
		float Speed = Troop->RunSpeed;
		float Back = Tuning->HeatBack;
		bool bSpearDown = false;
		if (IsMounted(O))
		{
			Weight = Tuning->ThreatRider;
			Base = Tuning->ThreatRiderRadius;
		}
		else if (IsRanged(O))
		{
			Weight = Tuning->ThreatArcher;
			Base = Tuning->ThreatArcherRadius;
			Speed = Troop->WalkSpeed;
		}
		else if (HasSpear(O) && O.bSpearLowered)
		{
			Weight = Tuning->ThreatSpearLowered;
			Base = Tuning->ThreatSpearRadius;
			Speed = Troop->WalkSpeed * Tuning->SpearLoweredSpeed;
			Back = Tuning->ThreatSpearBack * 0.5f;
			bSpearDown = true;
		}
		else if (HasSpear(O))
		{
			Weight = Tuning->ThreatSpearRaised;
			Speed = Troop->WalkSpeed;
		}
		const float Reach = ReachOf(O);
		const float Radius = Base + Reach + Speed * Tuning->ThreatReactTime;
		const FVector2D Fwd = DirFromYaw(O.Facing);
		const int32 X0 = FMath::Max(FMath::FloorToInt32((O.Position.X - Radius - HeatOrigin.X) / HeatCellSize), 0);
		const int32 X1 = FMath::Min(FMath::FloorToInt32((O.Position.X + Radius - HeatOrigin.X) / HeatCellSize), HeatW - 1);
		const int32 Y0 = FMath::Max(FMath::FloorToInt32((O.Position.Y - Radius - HeatOrigin.Y) / HeatCellSize), 0);
		const int32 Y1 = FMath::Min(FMath::FloorToInt32((O.Position.Y + Radius - HeatOrigin.Y) / HeatCellSize), HeatH - 1);
		TArray<float>& Field = HeatFine[O.Team & 1];
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2D Delta = HeatOrigin + FVector2D((X + 0.5f) * HeatCellSize, (Y + 0.5f) * HeatCellSize) - O.Position;
				const float D = static_cast<float>(Delta.Size());
				if (D >= Radius)
				{
					continue;
				}
				float Dot = 1.f;	// sur lui-même : devant
				if (D > 1.f)
				{
					Dot = static_cast<float>(FVector2D::DotProduct(Fwd, Delta / D));
				}
				// Devant = 1, derrière = Back, progressif sur les côtés.
				const float T = (Dot + 1.f) * 0.5f;
				float W = Weight * (Back + (1.f - Back) * T * T) * (1.f - D / Radius);
				if (bSpearDown && Dot > 0.5f && D > 1.f && D < Tuning->HeatSpearBlindDist)
				{
					W *= Tuning->HeatSpearBlindFactor;	// juste devant la pointe : trop près pour être piqué
				}
				Field[Y * HeatW + X] += W;
			}
		}
	}

	MarkHeat(1);
	// Blobs : la moyenne de chaque carré de HeatBlobFactor × HeatBlobFactor cases fines.
	BlobW = HeatW / HeatBlobFactor;
	BlobH = HeatH / HeatBlobFactor;
	for (int32 Team = 0; Team < 2; ++Team)
	{
		HeatBlob[Team].Reset();
		HeatBlob[Team].SetNumZeroed(BlobW * BlobH);
		for (int32 Y = 0; Y < HeatH; ++Y)
		{
			for (int32 X = 0; X < HeatW; ++X)
			{
				HeatBlob[Team][(Y / HeatBlobFactor) * BlobW + (X / HeatBlobFactor)] += HeatFine[Team][Y * HeatW + X];
			}
		}
		const float Inv = 1.f / (HeatBlobFactor * HeatBlobFactor);
		for (float& V : HeatBlob[Team])
		{
			V *= Inv;
		}
		// Brouillard : dans chaque blob, on ne garde que la part de ce camp que l'adversaire connaît (voisinage 3 × 3).
		if (Tuning->bFogOfWar && BlobW == FogW && BlobH == FogH)
		{
			for (int32 Y = 0; Y < BlobH; ++Y)
			{
				for (int32 X = 0; X < BlobW; ++X)
				{
					float All = 0.f;
					float Known = 0.f;
					for (int32 DY = -1; DY <= 1; ++DY)
					{
						for (int32 DX = -1; DX <= 1; ++DX)
						{
							const int32 NX = X + DX;
							const int32 NY = Y + DY;
							if (NX >= 0 && NY >= 0 && NX < BlobW && NY < BlobH)
							{
								All += WeightAll[Team][NY * BlobW + NX];
								Known += WeightKnown[Team][NY * BlobW + NX];
							}
						}
					}
					if (All > 0.f)
					{
						HeatBlob[Team][Y * BlobW + X] *= Known / All;
					}
				}
			}
		}
	}
	MarkHeat(2);
	++HeatVersion;
	UpdateControlLayers();
	MarkHeat(3);
}

float UABBattleSubsystem::HeatAt(const FVector2D& P, int32 HeatTeam) const
{
	if (HeatW == 0)
	{
		return 0.f;
	}
	const int32 X = FMath::FloorToInt32((P.X - HeatOrigin.X) / HeatCellSize);
	const int32 Y = FMath::FloorToInt32((P.Y - HeatOrigin.Y) / HeatCellSize);
	if (X < 0 || Y < 0 || X >= HeatW || Y >= HeatH)
	{
		return 0.f;
	}
	return HeatFine[HeatTeam & 1][Y * HeatW + X];
}

float UABBattleSubsystem::BlobHeatAt(const FVector2D& P, int32 HeatTeam) const
{
	if (HeatW == 0)
	{
		return 0.f;
	}
	const float Cell = HeatCellSize * HeatBlobFactor;
	const int32 X = FMath::FloorToInt32((P.X - HeatOrigin.X) / Cell);
	const int32 Y = FMath::FloorToInt32((P.Y - HeatOrigin.Y) / Cell);
	if (X < 0 || Y < 0 || X >= BlobW || Y >= BlobH)
	{
		return 0.f;
	}
	return HeatBlob[HeatTeam & 1][Y * BlobW + X];
}

float UABBattleSubsystem::TerrainSlowness(const FVector2D& P, const FVector2D& Dir, bool bMounted) const
{
	if (!Terrain || !Terrain->HasTerrain())
	{
		return 0.f;
	}
	const UABTerrainSettings* TS = Terrain->GetSettings();
	const FABSoilType& Soil = Terrain->GetSoilType(P);
	const float Steep = FMath::Clamp(Terrain->GetSlope(P, Dir, 200.f) / FMath::Max(TS->SteepSlope, 0.01f), -1.f, 1.f);
	float Speed = Soil.Speed * (1.f - (Steep > 0.f ? TS->UphillSpeedLoss * Steep : TS->DownhillSpeedLoss * -Steep)) * Terrain->CliffSpeedFactor(P, Dir, bMounted);
	if (bMounted && Terrain->IsForest(P))
	{
		Speed *= TS->MountedForestSpeed;
	}
	return 1.f / FMath::Max(Speed, 0.1f) - 1.f;
}

// =====================================================================
// Cohésion : l'enveloppe souple de la troupe
// =====================================================================

float UABBattleSubsystem::EnvelopeDistance(const FABSquadState& Q, const FVector2D& P, FVector2D& OutNearest) const
{
	const FVector2D Right(-Q.FrameDir.Y, Q.FrameDir.X);
	const FVector2D Delta = P - Q.FrameCenter;
	const float LX = static_cast<float>(FVector2D::DotProduct(Delta, Q.FrameDir));
	const float LY = static_cast<float>(FVector2D::DotProduct(Delta, Right));
	auto ToWorld = [&](float X, float Y) { return Q.FrameCenter + Q.FrameDir * X + Right * Y; };

	if (Q.Shape != EABFormation::Wedge)
	{
		// Rectangle (ligne, colonne, carré) : demi-profondeur EnvHalf.X, demi-largeur EnvHalf.Y.
		const float QX = FMath::Abs(LX) - Q.EnvHalf.X;
		const float QY = FMath::Abs(LY) - Q.EnvHalf.Y;
		OutNearest = ToWorld(FMath::Clamp(LX, -Q.EnvHalf.X, Q.EnvHalf.X), FMath::Clamp(LY, -Q.EnvHalf.Y, Q.EnvHalf.Y));
		return FMath::Sqrt(FMath::Square(FMath::Max(QX, 0.f)) + FMath::Square(FMath::Max(QY, 0.f))) + FMath::Min(FMath::Max(QX, QY), 0.f);
	}

	// Coin : triangle dont la pointe est devant. EnvHalf.X = hauteur, EnvHalf.Y = base.
	const float H = Q.EnvHalf.X;
	const FVector2D V[3] = { FVector2D(H * 2.f / 3.f, 0.f), FVector2D(-H / 3.f, Q.EnvHalf.Y * 0.5f), FVector2D(-H / 3.f, -Q.EnvHalf.Y * 0.5f) };
	const FVector2D L(LX, LY);
	float Best = FLT_MAX;
	FVector2D BestPoint = L;
	bool bInside = true;
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector2D A = V[i];
		const FVector2D B = V[(i + 1) % 3];
		const FVector2D AB = B - A;
		const float T = FMath::Clamp(static_cast<float>(FVector2D::DotProduct(L - A, AB) / FMath::Max(AB.SizeSquared(), 1.0)), 0.f, 1.f);
		const FVector2D C = A + AB * T;
		const float D = static_cast<float>(FVector2D::Distance(L, C));
		if (D < Best)
		{
			Best = D;
			BestPoint = C;
		}
		// Sommets dans le sens trigonométrique : dedans = à gauche des trois arêtes.
		if (AB.X * (L.Y - A.Y) - AB.Y * (L.X - A.X) < 0.f)
		{
			bInside = false;
		}
	}
	OutNearest = ToWorld(static_cast<float>(BestPoint.X), static_cast<float>(BestPoint.Y));
	return bInside ? -Best : Best;
}

float UABBattleSubsystem::EnvelopeExcess(const FABSoldier& S, const FVector2D& P, FVector2D& OutNearest) const
{
	if (!Tuning->bUseCohesion || S.Place != EABPlace::Fighter || !Squads.IsValidIndex(S.SquadId) || Squads[S.SquadId].InRanks <= 0)
	{
		OutNearest = P;
		return 0.f;
	}
	// Le bord est flou : seule la distance au-delà de FormationRadius compte.
	return FMath::Max(EnvelopeDistance(Squads[S.SquadId], P, OutNearest) - Tuning->FormationRadius, 0.f);
}

void UABBattleSubsystem::UpdateFormations()
{
	if (!Tuning->bUseCohesion)
	{
		return;
	}
	for (FABSquadState& Squad : Squads)
	{
		if (Squad.InRanks <= 0 || !Squad.Troop)
		{
			continue;
		}
		// Direction : vers la troupe ennemie la plus proche, qui tourne doucement (pas de danse).
		FVector2D Wanted = TeamForward[Squad.Team];
		double BestSq = DBL_MAX;
		for (const FABSquadState& O : Squads)
		{
			if (O.Team == Squad.Team || O.InRanks <= 0)
			{
				continue;
			}
			const double Sq = FVector2D::DistSquared(O.Centroid, Squad.Centroid);
			if (Sq < BestSq)
			{
				BestSq = Sq;
				Wanted = (O.Centroid - Squad.Centroid).GetSafeNormal();
			}
		}
		// La box suit le mouvement : vers là où l'officier veut aller (en marche), pas vers l'ennemi.
		if (Tuning->bFrameFollowsOfficerGoal)
		{
			const FABSoldier* Off = Soldiers.IsValidIndex(Squad.OfficerId) ? &Soldiers[Squad.OfficerId] : nullptr;
			if (Off && Off->IsActive() && Off->Act == EABSoldierAct::Advance && FVector2D::Distance(Off->Goal, Off->Position) > 300.f)
			{
				Wanted = (Off->Goal - Off->Position).GetSafeNormal();
			}
			else if (Squad.bNeutral && FVector2D::Distance(Squad.NeutralGoal, Squad.Centroid) > 300.f)
			{
				Wanted = (Squad.NeutralGoal - Squad.Centroid).GetSafeNormal();
			}
		}
		if (Wanted.IsNearlyZero())
		{
			Wanted = TeamForward[Squad.Team];
		}
		const FVector2D Turned = (Squad.FrameDir * (1.f - Tuning->FrameTurn) + Wanted * Tuning->FrameTurn).GetSafeNormal();
		Squad.FrameDir = Turned.IsNearlyZero() ? Wanted : Turned;

		// Forme : les ordres du joueur, puis ceux de l'officier. Cavalerie : en coin quand elle avance ou charge.
		const bool bMounted = Squad.Troop->bMounted;
		EABFormation Shape = Squad.GivenOrders.Formation;
		if (bMounted)
		{
			const bool bGoing = Squad.Shout == EABShout::None || Squad.Shout == EABShout::Advance || Squad.Shout == EABShout::Charge;
			Shape = bGoing ? EABFormation::Wedge : EABFormation::Line;
		}
		else if (Squad.Shout == EABShout::SpearSquare)
		{
			Shape = EABFormation::Hedgehog;
		}
		else if (Squad.Shout == EABShout::SpearLine)
		{
			Shape = EABFormation::Line;
		}
		Squad.Shape = Shape;

		// Taille : la place qu'il faut aux combattants encore en rang, avec l'écart voulu (la troupe fondue rétrécit).
		const int32 N = FMath::Max(Squad.FightersInRanks, 1);
		const float Spacing = Squad.Troop->Spacing * Tuning->FormationSpacing;
		if (Shape == EABFormation::Wedge)
		{
			Squad.EnvHalf.X = FMath::Sqrt(N / 0.4f) * Spacing;	// hauteur ; base = 0,8 × hauteur
			Squad.EnvHalf.Y = Squad.EnvHalf.X * 0.8f;
		}
		else
		{
			Squad.EnvHalf = ABFormation::HalfExtent(Shape, N, Squad.Troop->Files, Spacing);
		}

		// Centre : l'officier ; à pied il est au bord arrière de la ligne, à cheval il est dans la forme. Sans lui, le centre des combattants.
		Squad.FrameCenter = Squad.Centroid;
		if (Soldiers.IsValidIndex(Squad.OfficerId) && Soldiers[Squad.OfficerId].IsActive() && Squad.FightersInRanks > 0)
		{
			Squad.FrameCenter = Soldiers[Squad.OfficerId].Position + (bMounted ? FVector2D::ZeroVector : Squad.FrameDir * Squad.EnvHalf.X);
		}

		int32 Near = 0;
		int32 Total = 0;
		for (const int32 Id : Squad.Members)
		{
			const FABSoldier& S = Soldiers[Id];
			if (S.Place == EABPlace::Fighter && S.IsAlive() && S.Act != EABSoldierAct::Flee)
			{
				FVector2D Unused;
				++Total;
				Near += EnvelopeDistance(Squad, S.Position, Unused) < Tuning->FormationRadius ? 1 : 0;
			}
		}
		Squad.Cohesion = Total > 0 ? static_cast<float>(Near) / Total : 1.f;
	}
}

float UABBattleSubsystem::CohesionOf(const FABSoldier& S) const
{
	float C = 1.f - Spent(S) * Tuning->FormationFatigue;
	C *= 1.f - 0.5f * FMath::Min(S.Threat, 1.f);
	if (S.Act == EABSoldierAct::Fight)
	{
		C *= Tuning->FormationFightFactor;
	}
	C /= 1.f + 0.5f * FMath::Max(TerrainSlowness(S.Position, DirFromYaw(S.Facing), IsMounted(S)), 0.f);
	C *= 0.7f + 0.6f * S.Experience;
	return FMath::Clamp(C, 0.f, 1.f);
}

FVector2D UABBattleSubsystem::StayInFormation(const FABSoldier& S, const FVector2D& Fallback) const
{
	FVector2D Nearest;
	if (EnvelopeExcess(S, S.Position, Nearest) <= 0.f || CohesionOf(S) <= 0.2f)
	{
		return Fallback;
	}
	// Vers le bord de l'enveloppe, un peu en dedans.
	return Nearest + (Squads[S.SquadId].FrameCenter - Nearest).GetSafeNormal() * Tuning->FormationRadius * 0.5f;
}

float UABBattleSubsystem::HeatBalance(const FABSoldier& S, const FVector2D& Point) const
{
	if (!Tuning->bUseHeat || HeatW == 0)
	{
		return 1.f;
	}
	// Chaleur alliée contre chaleur ennemie, là où il est et là où il compte frapper (la plus forte des deux).
	const int32 Enemy = 1 - (S.Team & 1);
	const float Own = FMath::Max(HeatAt(S.Position, S.Team), HeatAt(Point, S.Team));
	const float Foe = FMath::Max(HeatAt(S.Position, Enemy), HeatAt(Point, Enemy));
	return (Own + 0.1f) / (Foe + 0.1f);
}

bool UABBattleSubsystem::ChargeIsWorth(const FABSoldier& S, const FVector2D& Point) const
{
	return HeatBalance(S, Point) >= Tuning->ChargeMinBalance;
}

FVector2D UABBattleSubsystem::SteerAround(const FABSoldier& S, const FVector2D& Goal) const
{
	if (!Tuning->bUseHeat && !Tuning->bUseCohesion)
	{
		return Goal;
	}
	const FVector2D To = Goal - S.Position;
	const float Dist = static_cast<float>(To.Size());
	// Les derniers mètres : il va droit à sa cible (c'est le contact, géré ailleurs), sauf s'il est hors de sa box :
	// la cohésion le rappelle alors même près du but, et la chaleur ne compte plus.
	const bool bNearGoal = Dist < Tuning->HeatLocalRadius;
	if (bNearGoal)
	{
		FVector2D Unused0;
		if (Dist < 1.f || EnvelopeExcess(S, S.Position, Unused0) <= 0.f)
		{
			return Goal;
		}
	}
	const FVector2D Dir = To / Dist;
	const float Len = FMath::Min(Tuning->HeatLookahead, Dist);
	const int32 EnemyTeam = 1 - (S.Team & 1);
	const bool bMounted = IsMounted(S);
	// Prudence : les recrues et les fatigués contournent plus, un « Chargez ! » entendu la coupe.
	float Aversion = Tuning->HeatAversion * (1.3f - 0.6f * S.Experience) * (1.f + 0.5f * Spent(S));
	if (bNearGoal)
	{
		Aversion = 0.f;
	}
	if (S.bHearsOfficer && FindSquad(S.SquadId) && FindSquad(S.SquadId)->Shout == EABShout::Charge)
	{
		Aversion *= Tuning->HeatChargeFactor;
	}
	if (S.bCharging)
	{
		Aversion *= Tuning->HeatChargeFactor;	// lancé à la charge, il ne se détourne plus pour la chaleur
	}
	// Lecture de la carte propre à son type : prudence face à la chaleur ennemie et au sol lent (menu), puis la table de couches.
	const EABMoverClass MoverClass = MoverClassOf(S);
	float DangerMul = Tuning->DangerMulFoot;
	float TerrainMul = Tuning->TerrainMulFoot;
	if (MoverClass == EABMoverClass::Rider)
	{
		DangerMul = Tuning->DangerMulRider;
		TerrainMul = Tuning->TerrainMulRider;
	}
	else if (MoverClass == EABMoverClass::Ranged)
	{
		DangerMul = Tuning->DangerMulRanged;
		TerrainMul = Tuning->TerrainMulRanged;
	}
	Aversion *= DangerMul;
	// Sa cible est-elle proche ? (la cavalerie se permet alors le terrain bloquant)
	const bool bTargetNear = Dist < Tuning->TargetNearDist || S.bCharging;
	FABInfluenceGates Gates;
	ComputeGates(S, Gates);
	// Au-delà de sa portée de connaissance, il n'a que les blobs de son officier, s'il l'entend.
	const bool bBlobs = S.bHearsOfficer || S.Place == EABPlace::Officer;

	// Cohésion : hors de l'enveloppe souple de sa troupe, il est attiré vers elle (d'autant plus qu'il en est loin et que sa cohésion est forte).
	FVector2D Unused;
	const float Excess0 = EnvelopeExcess(S, S.Position, Unused);
	float Pull = 0.f;
	if (Excess0 > 0.f)
	{
		Pull = Tuning->FormationPull * CohesionOf(S) * Excess0 / (Excess0 + Tuning->FormationRadius) * (IsMounted(S) ? Tuning->MountedFormationFactor : 1.f) * (S.bCharging ? Tuning->FormationChargeFactor : 1.f);
	}

	static const float Angles[] = { 0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f, 180.f };
	float BestScore = -FLT_MAX;
	FVector2D BestDir = Dir;
	bool bStraight = true;
	for (const float Angle : Angles)
	{
		const FVector2D D = Dir.GetRotated(Angle);
		float HeatSum = 0.f;
		float SlowSum = 0.f;
		float LayerSum = 0.f;
		for (int32 K = 1; K <= 3; ++K)
		{
			const float Along = Len * K / 3.f;
			const FVector2D P = S.Position + D * Along;
			HeatSum += Along <= Tuning->HeatLocalRadius ? HeatAt(P, EnemyTeam) : (bBlobs ? BlobHeatAt(P, EnemyTeam) : 0.f);
			SlowSum += TerrainSlowness(P, D, bMounted);
			LayerSum += LayerScore(S, MoverClass, P, Gates, bTargetNear);
		}
		const float Progress = Dist - static_cast<float>(FVector2D::Distance(S.Position + D * Len, Goal));
		float Score = Progress - Aversion * HeatSum / 3.f - Tuning->TerrainAversion * TerrainMul * Len * SlowSum / 3.f
			+ Len * LayerSum / 3.f;
		if (Pull > 0.f)
		{
			Score += Pull * (Excess0 - EnvelopeExcess(S, S.Position + D * Len, Unused));
		}
		if (Angle == 0.f)
		{
			Score += Tuning->HeatStraightBonus;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			BestDir = D;
			bStraight = Angle == 0.f;
		}
	}
	return bStraight ? Goal : S.Position + BestDir * Len;
}

namespace
{
	// Échantillon bilinéaire d'une grille W × H (valeurs au centre des cases de côté Cell) : un champ continu, sans marches.
	float SampleGrid(const TArray<float>& F, int32 W, int32 H, const FVector2D& Origin, float Cell, const FVector2D& P)
	{
		const float Fx = static_cast<float>((P.X - Origin.X) / Cell) - 0.5f;
		const float Fy = static_cast<float>((P.Y - Origin.Y) / Cell) - 0.5f;
		const int32 X0 = FMath::FloorToInt32(Fx);
		const int32 Y0 = FMath::FloorToInt32(Fy);
		const float Tx = Fx - X0;
		const float Ty = Fy - Y0;
		auto At = [&](int32 X, int32 Y) { return F[FMath::Clamp(Y, 0, H - 1) * W + FMath::Clamp(X, 0, W - 1)]; };
		return FMath::Lerp(FMath::Lerp(At(X0, Y0), At(X0 + 1, Y0), Tx), FMath::Lerp(At(X0, Y0 + 1), At(X0 + 1, Y0 + 1), Tx), Ty);
	}

	// Combien de sous-cases par côté pour rester sous un budget de boîtes dessinées.
	int32 SubdivisionFor(int32 Cells)
	{
		return FMath::Clamp(FMath::FloorToInt32(FMath::Sqrt(9000.f / FMath::Max(Cells, 1))), 1, 4);
	}

	// Un flou 3 × 3 pour adoucir les bords d'une carte 0/1.
	void Blur3(const TArray<float>& In, int32 W, int32 H, TArray<float>& Out)
	{
		Out.SetNumUninitialized(W * H);
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				float Sum = 0.f;
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					for (int32 DX = -1; DX <= 1; ++DX)
					{
						Sum += In[FMath::Clamp(Y + DY, 0, H - 1) * W + FMath::Clamp(X + DX, 0, W - 1)];
					}
				}
				Out[Y * W + X] = Sum / 9.f;
			}
		}
	}

	// Rampe continue : T de -1 (très dangereux : rouge sombre) à +1 (très attirant : bleu), jaune et vert clair près de 0.
	FColor RampColor(float T)
	{
		static const FLinearColor Neg[4] = { FLinearColor(1.f, 0.92f, 0.f), FLinearColor(1.f, 0.59f, 0.f), FLinearColor(1.f, 0.16f, 0.f), FLinearColor(0.59f, 0.f, 0.08f) };
		static const FLinearColor Pos[4] = { FLinearColor(0.67f, 1.f, 0.35f), FLinearColor(0.f, 0.9f, 0.27f), FLinearColor(0.f, 0.86f, 0.78f), FLinearColor(0.12f, 0.39f, 1.f) };
		const FLinearColor* Stops = T < 0.f ? Neg : Pos;
		const float U = FMath::Clamp(FMath::Abs(T), 0.f, 1.f) * 3.f;
		const int32 K = FMath::Min(FMath::FloorToInt32(U), 2);
		FColor C = FLinearColor::LerpUsingHSV(Stops[K], Stops[K + 1], U - K).ToFColor(true);
		C.A = static_cast<uint8>(FMath::Clamp(FMath::Abs(T) * 400.f, 0.f, 220.f));
		return C;
	}
}

// Les nappes (chaleur, vue globale, brouillard) : un vrai maillage translucide dont chaque sommet porte sa couleur,
// donc un dégradé continu, sans cases. Section 0 = chaleur, section 1 = brouillard. Reconstruit dix fois par seconde au plus.
void UABBattleSubsystem::UpdateOverlay()
{
	UWorld* World = GetWorld();
	if (!World || HeatW == 0)
	{
		return;
	}
	const bool bHeat = DebugHeatLevel >= 1 && DebugHeatLevel <= 4;
	const bool bGlobal = DebugHeatLevel == 6;
	const bool bFog = DebugFogMode != 0 && FogCW > 0;
	if (!IsValid(OverlayMesh))
	{
		if (!bHeat && !bGlobal && !bFog)
		{
			return;
		}
		AActor* Holder = World->SpawnActor<AActor>();
		OverlayMesh = NewObject<UProceduralMeshComponent>(Holder, TEXT("Nappes"));
		OverlayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OverlayMesh->SetCastShadow(false);
		Holder->SetRootComponent(OverlayMesh);
		OverlayMesh->RegisterComponent();
	}
	// On ne reconstruit que si quelque chose a changé (réglage, chaleur, brouillard), et pas plus de trois fois par seconde.
	const int64 Key = static_cast<int64>(DebugHeatLevel) + 16 * DebugViewClass + 256 * DebugFogMode
		+ (static_cast<int64>(HeatVersion) << 12) + (static_cast<int64>(FogVersion) << 36);
	const double Now = World->GetTimeSeconds();
	if (Key == OverlayKey || Now - OverlayLast < 0.33)
	{
		return;
	}
	OverlayKey = Key;
	OverlayLast = Now;
	const float Z0 = (Renderer ? Renderer->GroundZ : 0.f) + 30.f;
	if (!OverlayMaterial)
	{
		// Une matière sans éclairage, translucide, qui montre la couleur et l'opacité de chaque sommet (créée une fois).
#if WITH_EDITOR
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Translucent;
		M->SetShadingModel(MSM_Unlit);
		M->TwoSided = true;
		UMaterialExpressionVertexColor* VC = NewObject<UMaterialExpressionVertexColor>(M);
		M->GetExpressionCollection().AddExpression(VC);
		M->GetEditorOnlyData()->EmissiveColor.Connect(0, VC);
		M->GetEditorOnlyData()->Opacity.Connect(4, VC);
		M->PostEditChange();
		OverlayMaterial = M;
#else
		OverlayMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
#endif
	}
	UMaterialInterface* Mat = OverlayMaterial;

	// Construit une nappe : une grille de sommets (Cell / Sub de pas), couleur de chaque sommet donnée par ColorAt (alpha 0 = rien).
	auto BuildSection = [&](int32 Section, int32 W, int32 H, float Cell, float Lift, TFunctionRef<FColor(const FVector2D&)> ColorAt)
	{
		const int32 Sub = SubdivisionFor(W * H);
		const float Step = Cell / Sub;
		const int32 NX = W * Sub + 1;
		const int32 NY = H * Sub + 1;
		TArray<FVector> Verts;
		TArray<FColor> Cols;
		Verts.SetNumUninitialized(NX * NY);
		Cols.SetNumUninitialized(NX * NY);
		for (int32 J = 0; J < NY; ++J)
		{
			for (int32 I = 0; I < NX; ++I)
			{
				const FVector2D P = HeatOrigin + FVector2D(I * Step, J * Step);
				Verts[J * NX + I] = FVector(P, Z0 + GetGroundHeight(P) + Lift);
				Cols[J * NX + I] = ColorAt(P);
			}
		}
		TArray<int32> Tris;
		for (int32 J = 0; J + 1 < NY; ++J)
		{
			for (int32 I = 0; I + 1 < NX; ++I)
			{
				const int32 A = J * NX + I;
				const int32 B = A + 1;
				const int32 C = A + NX;
				const int32 D = C + 1;
				if (Cols[A].A == 0 && Cols[B].A == 0 && Cols[C].A == 0 && Cols[D].A == 0)
				{
					continue;
				}
				// Les deux faces (le matériau peut n'en montrer qu'une).
				Tris.Append({ A, C, B, B, C, D, A, B, C, B, D, C });
			}
		}
		if (Tris.Num() == 0)
		{
			OverlayMesh->ClearMeshSection(Section);
			return;
		}
		TArray<FVector> Normals;
		Normals.Init(FVector::UpVector, Verts.Num());
		TArray<FVector2D> UV;
		UV.Init(FVector2D::ZeroVector, Verts.Num());
		OverlayMesh->CreateMeshSection(Section, Verts, Tris, Normals, UV, Cols, TArray<FProcMeshTangent>(), false);
		OverlayMesh->SetMaterial(Section, Mat);
	};

	// Section 0 : chaleur (niveaux 1 à 4) ou vue globale (niveau 6).
	if (bHeat)
	{
		const bool bBlob = DebugHeatLevel == 4;
		const float Cell = bBlob ? HeatCellSize * HeatBlobFactor : HeatCellSize;
		const int32 W = bBlob ? BlobW : HeatW;
		const int32 H = bBlob ? BlobH : HeatH;
		const TArray<float>& F0 = bBlob ? HeatBlob[0] : HeatFine[0];
		const TArray<float>& F1 = bBlob ? HeatBlob[1] : HeatFine[1];
		const bool bShow0 = bBlob || DebugHeatLevel == 1 || DebugHeatLevel == 3;
		const bool bShow1 = bBlob || DebugHeatLevel == 2 || DebugHeatLevel == 3;
		if (F0.Num() == W * H && F1.Num() == W * H)
		{
			BuildSection(0, W, H, Cell, 20.f, [&](const FVector2D& P)
			{
				const float V0 = bShow0 ? SampleGrid(F0, W, H, HeatOrigin, Cell, P) : 0.f;
				const float V1 = bShow1 ? SampleGrid(F1, W, H, HeatOrigin, Cell, P) : 0.f;
				const float V = FMath::Max(V0, V1);
				if (V < 0.05f)
				{
					return FColor(0, 0, 0, 0);
				}
				const uint8 A = static_cast<uint8>(FMath::Clamp(V * 45.f, 0.f, 230.f));
				return V0 >= V1 ? FColor(255, 60, 20, A) : FColor(30, 100, 255, A);
			});
		}
	}
	else if (bGlobal)
	{
		const int32 ViewTeam = DebugViewClass / 3;
		const EABMoverClass Class = static_cast<EABMoverClass>(DebugViewClass % 3);
		FABSoldier Probe;
		Probe.Team = ViewTeam;
		FABInfluenceGates Gates;
		for (float& G : Gates.Value)
		{
			G = 1000.f;
		}
		const FVector2D Fwd = TeamForward[ViewTeam];
		const float Cell = HeatCellSize * 2.f;
		const int32 CW = FMath::CeilToInt32(HeatW * HeatCellSize / Cell);
		const int32 CH = FMath::CeilToInt32(HeatH * HeatCellSize / Cell);
		TArray<float> Scores;
		Scores.SetNumUninitialized(CW * CH);
		for (int32 Y = 0; Y < CH; ++Y)
		{
			for (int32 X = 0; X < CW; ++X)
			{
				const FVector2D C = HeatOrigin + FVector2D((X + 0.5f) * Cell, (Y + 0.5f) * Cell);
				Scores[Y * CW + X] = -HeatAt(C, 1 - ViewTeam) - Tuning->TerrainAversion * TerrainSlowness(C, Fwd, Class == EABMoverClass::Rider)
					+ LayerScore(Probe, Class, C, Gates, false);
			}
		}
		BuildSection(0, CW, CH, Cell, 20.f, [&](const FVector2D& P)
		{
			const float T = FMath::Clamp(SampleGrid(Scores, CW, CH, HeatOrigin, Cell, P) / 1.5f, -1.f, 1.f);
			return FMath::Abs(T) < 0.03f ? FColor(0, 0, 0, 0) : RampColor(T);
		});
	}
	else
	{
		OverlayMesh->ClearMeshSection(0);
	}

	// Section 1 : brouillard (noir jamais vu, gris vu puis perdu, clair vu), bords flous, au-dessus des soldats.
	const int32 N = FogCW * FogCH;
	if (bFog && FogVisible[0].Num() == N && FogVisible[1].Num() == N && FogExplored[0].Num() == N && FogExplored[1].Num() == N)
	{
		const int32 ViewTeam = DebugFogMode == 2 ? 1 : 0;
		const bool bBoth = DebugFogMode == 3;
		TArray<float> Vis0;
		TArray<float> Exp0;
		Vis0.SetNumUninitialized(N);
		Exp0.SetNumUninitialized(N);
		for (int32 I = 0; I < N; ++I)
		{
			Vis0[I] = bBoth ? ((FogVisible[0][I] || FogVisible[1][I]) ? 1.f : 0.f) : (FogVisible[ViewTeam][I] ? 1.f : 0.f);
			Exp0[I] = bBoth ? ((FogExplored[0][I] || FogExplored[1][I]) ? 1.f : 0.f) : (FogExplored[ViewTeam][I] ? 1.f : 0.f);
		}
		TArray<float> Vis;
		TArray<float> Exp;
		Blur3(Vis0, FogCW, FogCH, Vis);
		Blur3(Exp0, FogCW, FogCH, Exp);
		const float Cell = HeatCellSize * 2.f;
		BuildSection(1, FogCW, FogCH, Cell, 450.f, [&](const FVector2D& P)
		{
			const float Dark = 1.f - SampleGrid(Vis, FogCW, FogCH, HeatOrigin, Cell, P);
			if (Dark < 0.02f)
			{
				return FColor(0, 0, 0, 0);
			}
			const float E = SampleGrid(Exp, FogCW, FogCH, HeatOrigin, Cell, P);
			return FColor(static_cast<uint8>(110.f * E), static_cast<uint8>(110.f * E), static_cast<uint8>(120.f * E), static_cast<uint8>(FMath::Clamp(Dark * 300.f, 0.f, 255.f)));
		});
	}
	else
	{
		OverlayMesh->ClearMeshSection(1);
	}
}

void UABBattleSubsystem::DrawHeatDebug() const
{
	if (!GetWorld())
	{
		return;
	}
	const float Z = (Renderer ? Renderer->GroundZ : 0.f) + 30.f;
	if (DebugFogMode != 0 && HeatW > 0 && FogCW > 0)
	{
		// Le voile lui-même est dessiné par UpdateOverlay ; ici, seulement les cercles des troupes ennemies connues ou perdues de vue.
		const int32 ViewTeam = DebugFogMode == 2 ? 1 : 0;
		{
			if (DebugFogMode != 3 && SquadSeen[ViewTeam].Num() == Squads.Num())
			{
				for (const FABSquadState& Q : Squads)
				{
					if (Q.Team == ViewTeam || Q.InRanks <= 0 || SquadSeen[ViewTeam][Q.Id] < 0.0)
					{
						continue;
					}
					const bool bNow = BattleTime - SquadSeen[ViewTeam][Q.Id] < Tuning->FogMemory;
					const FVector2D P = bNow ? Q.Centroid : SquadSeenPos[ViewTeam][Q.Id];
					DrawDebugCircle(GetWorld(), FVector(P, Z + GetGroundHeight(P) + 450.f), Q.EnvHalf.GetMax() + 300.f, 32,
						bNow ? FColor::Yellow : FColor(170, 170, 170), false, 0.f, 0, 30.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
				}
			}
		}
	}
	if (DebugFormations || DebugHeatLevel == 5)
	{
		// Places de formation : un point par place, un trait du centre du cadre vers l'avant.
		for (const FABSquadState& Squad : Squads)
		{
			if (Squad.InRanks <= 0)
			{
				continue;
			}
			const FColor Col = Squad.Team == 0 ? FColor(255, 40, 40) : FColor(40, 220, 255);
			const FVector2D Right(-Squad.FrameDir.Y, Squad.FrameDir.X);
			TArray<FVector2D, TInlineAllocator<4>> Corners;
			if (Squad.Shape == EABFormation::Wedge)
			{
				const float H = Squad.EnvHalf.X;
				Corners.Add(FVector2D(H * 2.f / 3.f, 0.f));
				Corners.Add(FVector2D(-H / 3.f, Squad.EnvHalf.Y * 0.5f));
				Corners.Add(FVector2D(-H / 3.f, -Squad.EnvHalf.Y * 0.5f));
			}
			else
			{
				Corners.Add(FVector2D(Squad.EnvHalf.X, Squad.EnvHalf.Y));
				Corners.Add(FVector2D(-Squad.EnvHalf.X, Squad.EnvHalf.Y));
				Corners.Add(FVector2D(-Squad.EnvHalf.X, -Squad.EnvHalf.Y));
				Corners.Add(FVector2D(Squad.EnvHalf.X, -Squad.EnvHalf.Y));
			}
			for (int32 i = 0; i < Corners.Num(); ++i)
			{
				const FVector2D A2 = Squad.FrameCenter + Squad.FrameDir * Corners[i].X + Right * Corners[i].Y;
				const FVector2D B2 = Squad.FrameCenter + Squad.FrameDir * Corners[(i + 1) % Corners.Num()].X + Right * Corners[(i + 1) % Corners.Num()].Y;
				const FVector PA(A2, Z + GetGroundHeight(A2) + 120.f);
				const FVector PB(B2, Z + GetGroundHeight(B2) + 120.f);
				DrawDebugLine(GetWorld(), PA, PB, Col, false, 0.f, 0, 25.f);
				DrawDebugLine(GetWorld(), PA, PA + FVector(0.f, 0.f, 350.f), Col, false, 0.f, 0, 15.f);	// un poteau à chaque coin
			}
			// Le centre du cadre (où se tient l'officier à cheval) : un grand point et un trait vers l'avant.
			const FVector A(Squad.FrameCenter, Z + GetGroundHeight(Squad.FrameCenter) + 120.f);
			DrawDebugLine(GetWorld(), A, A + FVector(Squad.FrameDir * 1000.f, 0.f), Col, false, 0.f, 0, 25.f);
			DrawDebugPoint(GetWorld(), A, 40.f, FColor::White, false, 0.f);
		}
	}
}

int32 UABBattleSubsystem::CountPlantedSpears(const FABSoldier& Rider, const FVector2D& Point, float Radius) const
{
	// Les lances qui comptent : près du trajet entre le cavalier et sa cible, couchées, la pointe vers lui.
	const FVector2D A = Rider.Position;
	const FVector2D AB = Point - A;
	const float Len2 = FMath::Max(AB.SizeSquared(), 1.f);
	int32 Count = 0;
	FABNearList Near3654;
	GatherNear((A + Point) * 0.5, static_cast<float>(AB.Size()) * 0.5f + Radius, Near3654);
	for (const int32 NearId : Near3654)
	{
		const FABSoldier& O = Soldiers[NearId];
		if (O.Team == Rider.Team || !O.IsActive() || !HasSpear(O) || !O.bSpearLowered)
		{
			continue;
		}
		const float T = FMath::Clamp(FVector2D::DotProduct(O.Position - A, AB) / Len2, 0.f, 1.f);
		if (FVector2D::Distance(O.Position, A + AB * T) <= Radius && IsInFront(O, Rider.Position))
		{
			++Count;
		}
	}
	return Count;
}

void UABBattleSubsystem::AssignGuards()
{
	for (FABSquadState& Squad : Squads)
	{
		Squad.GuardedSquadId = INDEX_NONE;
		Squad.ThreatDir = TeamForward[Squad.Team];
		if (!Squad.Troop || !Squad.Troop->bGuardsArchers)
		{
			continue;
		}
		// La troupe d'archers alliée la plus proche, si elle est assez près.
		float Best = Tuning->ArcherGuardDistance;
		for (const FABSquadState& Other : Squads)
		{
			if (Other.Team != Squad.Team || Other.Id == Squad.Id || !Other.Troop || Other.Troop->Range <= 0.f)
			{
				continue;
			}
			const float D = FVector2D::Distance(Squad.Home, Other.Home);
			if (D <= Best)
			{
				Best = D;
				Squad.GuardedSquadId = Other.Id;
			}
		}
		if (Squad.GuardedSquadId != INDEX_NONE)
		{
			UE_LOG(LogAutoBattler, Log, TEXT("Les %s n°%d (camp %d) protègent les %s n°%d"), *Squad.Troop->DisplayName.ToString(),
				Squad.Id, Squad.Team, *Squads[Squad.GuardedSquadId].Troop->DisplayName.ToString(), Squad.GuardedSquadId);
		}
	}
}

// =====================================================================
// Grille spatiale
// =====================================================================

void UABBattleSubsystem::BuildGrid()
{
	GridSlack = 0.f;
	GridW = GridH = 0;
	GridStart.Reset();
	GridIds.Reset();
	if (Soldiers.Num() == 0)
	{
		return;
	}

	// Le rectangle qui contient tous les soldats (morts compris : on peut encore achever un blessé à terre).
	FVector2D Min(FLT_MAX, FLT_MAX);
	FVector2D Max(-FLT_MAX, -FLT_MAX);
	for (const FABSoldier& S : Soldiers)
	{
		Min.X = FMath::Min(Min.X, S.Position.X);
		Min.Y = FMath::Min(Min.Y, S.Position.Y);
		Max.X = FMath::Max(Max.X, S.Position.X);
		Max.Y = FMath::Max(Max.Y, S.Position.Y);
	}

	// Cases de 10 m ; plus grandes si le terrain est immense (au plus ~250 000 cases).
	GridCell = 1000.f;
	const FVector2D Size = Max - Min + FVector2D(1.f, 1.f);
	while ((Size.X / GridCell + 1.f) * (Size.Y / GridCell + 1.f) > 250000.f)
	{
		GridCell *= 2.f;
	}
	GridOrigin = Min;
	GridW = FMath::FloorToInt32(Size.X / GridCell) + 1;
	GridH = FMath::FloorToInt32(Size.Y / GridCell) + 1;

	// Rangement par case (tri par comptage) : on parcourt les soldats par Id croissant, chaque case garde donc cet ordre.
	auto CellOf = [this](const FVector2D& P)
	{
		const int32 X = FMath::Clamp(FMath::FloorToInt32((P.X - GridOrigin.X) / GridCell), 0, GridW - 1);
		const int32 Y = FMath::Clamp(FMath::FloorToInt32((P.Y - GridOrigin.Y) / GridCell), 0, GridH - 1);
		return Y * GridW + X;
	};
	GridStart.SetNumZeroed(GridW * GridH + 1);
	for (const FABSoldier& S : Soldiers)
	{
		++GridStart[CellOf(S.Position) + 1];
	}
	for (int32 c = 1; c < GridStart.Num(); ++c)
	{
		GridStart[c] += GridStart[c - 1];
	}
	TArray<int32> Fill(GridStart.GetData(), GridStart.Num() - 1);

	// Le plus grand cercle de menace possible pendant ce pas (voir ThreatAt), quel que soit l'état du soldat.
	ThreatRadiusMax = 0.f;
	if (Tuning)
	{
		const float BaseMax = FMath::Max(FMath::Max(Tuning->ThreatFootRadius, Tuning->ThreatRiderRadius),
			FMath::Max(Tuning->ThreatArcherRadius, Tuning->ThreatSpearRadius));
		for (const FABSoldier& S : Soldiers)
		{
			const UABTroopData* Troop = TroopOf(S);
			const float Reach = FMath::Max(ABEquipment::Size(S.WeaponSize).Reach, ABEquipment::Size(S.SidearmSize).Reach);
			const float Speed = FMath::Max3(Troop->RunSpeed, Troop->WalkSpeed, Troop->WalkSpeed * Tuning->SpearLoweredSpeed);
			ThreatRadiusMax = FMath::Max(ThreatRadiusMax, BaseMax + Reach + Speed * Tuning->ThreatReactTime);
		}
	}
	GridIds.SetNumUninitialized(Soldiers.Num());
	for (const FABSoldier& S : Soldiers)
	{
		GridIds[Fill[CellOf(S.Position)]++] = S.Id;
	}
}

void UABBattleSubsystem::NoteMoved(const FABSoldier& S)
{
	// La grille a rangé chacun là où il était au début du pas (PrevPosition) : s'il a bougé de D, il faut chercher
	// D plus loin pour être sûr de le trouver.
	GridSlack = FMath::Max(GridSlack, static_cast<float>(FVector2D::Distance(S.Position, S.PrevPosition)));
}

void UABBattleSubsystem::GatherNear(const FVector2D& Point, float Radius, FABNearList& Out) const
{
	Out.Reset();

	auto TakeEveryone = [this, &Out]()
	{
		Out.SetNumUninitialized(Soldiers.Num());
		for (int32 i = 0; i < Soldiers.Num(); ++i)
		{
			Out[i] = i;
		}
	};
	const float R = Radius + GridSlack + 1.f;	// +1 cm : marge contre les arrondis
	const int32 X0 = FMath::Max(FMath::FloorToInt32((Point.X - R - GridOrigin.X) / GridCell), 0);
	const int32 X1 = FMath::Min(FMath::FloorToInt32((Point.X + R - GridOrigin.X) / GridCell), GridW - 1);
	const int32 Y0 = FMath::Max(FMath::FloorToInt32((Point.Y - R - GridOrigin.Y) / GridCell), 0);
	const int32 Y1 = FMath::Min(FMath::FloorToInt32((Point.Y + R - GridOrigin.Y) / GridCell), GridH - 1);
	if (CVarUseGrid.GetValueOnAnyThread() == 0 || GridW == 0)
	{
		// Sans grille : tout le monde, par Id croissant.
		TakeEveryone();
		return;
	}
	int32 CellsUsed = 0;
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			const int32 C = Y * GridW + X;
			const int32 Begin = GridStart[C];
			const int32 End = GridStart[C + 1];
			if (Begin == End)
			{
				continue;
			}
			// Case entièrement hors du cercle : personne dedans ne peut être assez près.
			const double Nx = FMath::Clamp<double>(Point.X, GridOrigin.X + X * GridCell, GridOrigin.X + (X + 1) * GridCell);
			const double Ny = FMath::Clamp<double>(Point.Y, GridOrigin.Y + Y * GridCell, GridOrigin.Y + (Y + 1) * GridCell);
			if (FMath::Square(Nx - Point.X) + FMath::Square(Ny - Point.Y) > FMath::Square(static_cast<double>(R)))
			{
				continue;
			}
			Out.Append(GridIds.GetData() + Begin, End - Begin);
			++CellsUsed;
		}
	}
	// Même ordre que l'ancienne boucle sur tous les soldats : par Id croissant.
	// Presque toute l'armée dans le cercle (longue vue) : plus rapide de la prendre toute que de trier.
	if (Out.Num() * 2 > Soldiers.Num())
	{
		TakeEveryone();
	}
	else if (CellsUsed > 1)
	{
		Out.Sort();
	}
}

float UABBattleSubsystem::SightRadius(const FABSoldier& S) const
{
	float Range, Focus, Periphery;
	GetVision(S, Range, Focus, Periphery);
	return FMath::Max(Range, Tuning->SenseRadius);
}

uint32 UABBattleSubsystem::ComputeFingerprint() const
{
	uint32 Hash = GetTypeHash(Soldiers.Num());
	for (const FABSoldier& S : Soldiers)
	{
		Hash = HashCombine(Hash, GetTypeHash(S.Position.X));
		Hash = HashCombine(Hash, GetTypeHash(S.Position.Y));
		Hash = HashCombine(Hash, GetTypeHash(S.Facing));
		Hash = HashCombine(Hash, GetTypeHash(S.HitPoints));
		Hash = HashCombine(Hash, GetTypeHash(S.Exhaustion));
		Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(S.Act)));
	}
	Hash = HashCombine(Hash, GetTypeHash(Projectiles.Num()));
	return Hash;
}

const UABTroopData* UABBattleSubsystem::TroopOf(const FABSoldier& S) const
{
	return Squads[S.SquadId].Troop;
}

FVector2D UABBattleSubsystem::FleePoint(const FABSoldier& S) const
{
	// Vers l'arrière de son camp, hors du terrain, chacun de son côté : à droite, à gauche, pas tous au même endroit.
	const FVector2D Forward = TeamForward[S.Team];
	const FVector2D Right(-Forward.Y, Forward.X);
	const float Side = static_cast<float>((S.Id * 7919) % 201 - 100) / 100.f;	// de -1 à 1, toujours le même pour un soldat
	return TeamHome[S.Team] - Forward * Tuning->FleeExitDistance + Right * Side * Tuning->FleeSpread;
}

// Carte du brouillard (cases de 2 × HeatCellSize) : vu en ce moment, et déjà vu un jour.
// Chaque observateur lance des rayons en étoile : le long d'un rayon, une case est vue tant que le sol ne se cache pas derrière une
// bosse déjà rencontrée (ligne d'horizon). C'est une centaine de fois moins coûteux qu'un test de vue par case. Le travail est réparti sur
// FogSlices rafraîchissements (un huitième des observateurs chacun) ; la carte « vue en ce moment » est remplacée quand le cycle est complet.
void UABBattleSubsystem::UpdateFogMap()
{
	constexpr int32 FogSlices = 8;
	const float Cell = HeatCellSize * 2.f;
	const int32 CW = FMath::CeilToInt32(HeatW * HeatCellSize / Cell);
	const int32 CH = FMath::CeilToInt32(HeatH * HeatCellSize / Cell);
	const int32 N = CW * CH;
	bool bFirst = false;
	if (FogVisible[0].Num() != N || FogExplored[0].Num() != N || FogVisibleNext[0].Num() != N)
	{
		// Première fois (ou grille changée) : cartes vides, et un cycle complet d'un coup pour ne pas partir dans le noir.
		FogCW = CW;
		FogCH = CH;
		for (int32 T = 0; T < 2; ++T)
		{
			FogVisible[T].Init(0, N);
			FogVisibleNext[T].Init(0, N);
			FogExplored[T].Init(0, N);
		}
		bFirst = true;
		FogStepCounter = 0;
	}
	const bool bHasTerrain = Terrain && Terrain->HasTerrain() && Terrain->GetSettings();
	const float Eye = bHasTerrain ? Terrain->GetSettings()->SightEyeHeight : 0.f;

	auto ProcessSlice = [&](int32 Slice)
	{
		if (Slice == 0)
		{
			for (int32 T = 0; T < 2; ++T)
			{
				FogVisibleNext[T].Init(0, N);
			}
		}
		for (const FABSoldier& V : Soldiers)
		{
			// Les officiers et un soldat sur 24 suffisent (les vues se recouvrent) ; chaque tranche en traite un huitième.
			if (!V.IsActive() || (V.Place != EABPlace::Officer && V.Id % 24 != 0) || (V.Id % FogSlices) != Slice)
			{
				continue;
			}
			TArray<uint8>& Next = FogVisibleNext[V.Team & 1];
			const float R = SightRadius(V);
			auto Mark = [&](const FVector2D& Q)
			{
				const int32 X = FMath::FloorToInt32((Q.X - HeatOrigin.X) / Cell);
				const int32 Y = FMath::FloorToInt32((Q.Y - HeatOrigin.Y) / Cell);
				if (X >= 0 && Y >= 0 && X < CW && Y < CH)
				{
					Next[Y * CW + X] = 1;
				}
			};
			Mark(V.Position);
			const float Z0 = (bHasTerrain ? Terrain->GetHeight(V.Position) : 0.f) + Eye;
			const int32 Rays = FMath::Clamp(FMath::CeilToInt32(2.f * PI * R / (Cell * 0.7f)), 16, 160);
			const float Step = Cell * 0.5f;
			for (int32 K = 0; K < Rays; ++K)
			{
				const float Angle = 2.f * PI * K / Rays;
				const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
				float MaxSlope = -FLT_MAX;
				for (float T = Step; T <= R; T += Step)
				{
					const FVector2D Q = V.Position + Dir * T;
					if (bHasTerrain)
					{
						const float Slope = (Terrain->GetHeight(Q) - Z0) / T;
						if (Slope < MaxSlope)
						{
							continue;	// caché derrière une bosse
						}
						MaxSlope = Slope;
					}
					Mark(Q);
				}
			}
		}
		if (Slice == FogSlices - 1)
		{
			for (int32 T = 0; T < 2; ++T)
			{
				FogVisible[T] = FogVisibleNext[T];
				for (int32 I = 0; I < N; ++I)
				{
					FogExplored[T][I] |= FogVisible[T][I];
				}
			}
			FogCW = CW;
			FogCH = CH;
			++FogVersion;
		}
	};

	if (bFirst)
	{
		for (int32 Slice = 0; Slice < FogSlices; ++Slice)
		{
			ProcessSlice(Slice);
		}
		FogStepCounter = 0;
		return;
	}
	ProcessSlice(FogStepCounter++ % FogSlices);
}
