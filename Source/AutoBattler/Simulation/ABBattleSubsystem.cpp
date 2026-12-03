#include "Simulation/ABBattleSubsystem.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABBehaviorTuning.h"
#include "Data/ABEquipment.h"
#include "Data/ABTroopData.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABFormation.h"
#include "Visual/ABSquadActor.h"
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
		default:                   return TEXT("");
		}
	}
}

// =====================================================================
// Mise en place
// =====================================================================

void UABBattleSubsystem::ClearBattle()
{
	for (AABSquadActor* Visual : Visuals)
	{
		if (IsValid(Visual))
		{
			Visual->Destroy();
		}
	}
	Visuals.Reset();
	Squads.Reset();
	Soldiers.Reset();
	Projectiles.Reset();
	bRunning = false;
	bOver = false;
	Winner = INDEX_NONE;
	Accumulator = 0.f;
	BattleTime = 0.f;
	OnBattleReset.Broadcast();
}

void UABBattleSubsystem::SetTuning(const UABBehaviorTuning* InTuning)
{
	Tuning = InTuning;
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
		const bool bOfficer = Spawn.bHasOfficer && Troop->Soldiers >= 3;
		const int32 Fighters = Troop->Soldiers - (bOfficer ? 1 : 0);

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
			// Équipement : chacun le sien, acheté avec son budget (voir ABEquipment::Outfit).
			FString Kit;
			ABEquipment::Outfit(*Troop, SpawnRng, S.Armor, S.Sidearm, Kit);
			UE_LOG(LogAutoBattler, Log, TEXT("%s n°%d (camp %d) : %s"), *Troop->DisplayName.ToString(), S.Id, Team, *Kit);
			S.Experience = FMath::Clamp(Troop->BaseExperience + SpawnRng.FRandRange(-0.1f, 0.1f) + (Place == EABPlace::Officer ? 0.3f : 0.f), 0.f, 1.f);
			S.Morale = FMath::Clamp(Troop->BaseMorale + SpawnRng.FRandRange(-10.f, 10.f) + (Place == EABPlace::Officer ? 10.f : 0.f), 0.f, 100.f);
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
		// L'officier fait partie de la ligne, juste en retrait derrière ses hommes.
		if (bOfficer)
		{
			AddSoldier(EABPlace::Officer, FVector2D(-(Tuning ? Tuning.Get() : GetDefault<UABBehaviorTuning>())->OfficerSetBack, 0.f));
		}
		Squad.StartCount = Squad.Members.Num();
		Squads.Add(Squad);

		// Le visuel.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AABSquadActor* Visual = GetWorld()->SpawnActor<AABSquadActor>(AABSquadActor::StaticClass(),
			FVector(Squad.Home, Zone->GetActorLocation().Z), FRotator(0.f, Squad.HomeFacing, 0.f), Params);
		if (Visual)
		{
			Visual->Init(Squad.Id, Team);
			Visuals.Add(Visual);
		}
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
			// Son propre seuil de fuite : les plus fragiles partent d'abord, les vétérans tiennent plus longtemps.
			S.FleeThreshold = Tuning->FleeMorale + Rng.FRandRange(-1.f, 1.f) * Tuning->FleeMoraleSpread - S.Experience * Tuning->FleeMoraleSpread;
			S.ReloadTimer = Rng.FRandRange(0.f, 2.f);
			S.AttackTimer = Rng.FRandRange(0.f, 1.f);
		}
	}
	for (FABSquadState& Squad : Squads)
	{
		Squad.ShoutTimer = Rng.FRandRange(0.f, Tuning->ShoutInterval);
	}
	bRunning = true;
	UE_LOG(LogAutoBattler, Log, TEXT("Bataille lancée, graine %d"), Seed);
}

void UABBattleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bRunning)
	{
		return;
	}

	// Pas fixe : le résultat ne dépend pas du nombre d'images par seconde.
	// On borne le retard rattrapé pour ne pas geler le jeu après une pause du débogueur.
	Accumulator = FMath::Min(Accumulator + DeltaTime, 1.f);
	while (Accumulator >= StepSeconds)
	{
		SimulateStep(StepSeconds);
		Accumulator -= StepSeconds;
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

	for (FABSoldier& S : Soldiers)
	{
		S.PrevPosition = S.Position;
	}
	UpdateSquads();

	// 1. Les officiers crient leurs ordres.
	for (FABSquadState& Squad : Squads)
	{
		Squad.ShoutTimer -= Dt;
		if (Squad.ShoutTimer <= 0.f)
		{
			Squad.ShoutTimer += Tuning->ShoutInterval;
			OfficerShouts(Squad);
		}
	}

	// 2. Chaque soldat regarde et décide, à son rythme (temps de réaction).
	for (FABSoldier& S : Soldiers)
	{
		if (!S.IsAlive())
		{
			continue;
		}
		S.DecisionTimer -= Dt;
		if (S.DecisionTimer <= 0.f)
		{
			S.DecisionTimer += Tuning->DecisionInterval;
			Perceive(S);
			Decide(S);
		}
	}

	// 3. Tension, déplacements, coups, tirs, moral.
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsAlive())
		{
			UpdateStress(S, Dt);
			UpdateWounds(S, Dt);
		}
		if (S.IsAlive())
		{
			Move(S, Dt);
		}
	}
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsActive())
		{
			Melee(S, Dt);
			Shoot(S, Dt);
		}
	}
	UpdateProjectiles(Dt);
	for (FABSoldier& S : Soldiers)
	{
		if (S.IsAlive())
		{
			UpdateMorale(S, Dt);
		}
	}

	// 4. Fin de bataille.
	if (!bOver)
	{
		CheckEnd();
	}
}

// =====================================================================
// Vision et perception
// =====================================================================

void UABBattleSubsystem::GetVision(const FABSoldier& S, float& OutRange, float& OutFocus, float& OutPeriphery) const
{
	// La tension resserre la vision, progressivement. L'expérience et le rang d'officier l'en protègent.
	float T = S.Stress * (1.f - S.Experience * Tuning->ExperienceVision);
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
	OutRange = FMath::Lerp(Tuning->CalmRange, Tuning->TenseRange, T);
	OutFocus = FMath::Lerp(Tuning->CalmFocusHalfAngle, Tuning->TenseFocusHalfAngle, T);
	OutPeriphery = FMath::Max(OutFocus + 1.f, FMath::Lerp(Tuning->CalmPeripheryHalfAngle, Tuning->TensePeripheryHalfAngle, T));
}

bool UABBattleSubsystem::CanSee(const FABSoldier& S, const FVector2D& Point, bool bWithSense) const
{
	const float Dist = FVector2D::Distance(S.Position, Point);
	if (bWithSense && Dist <= Tuning->SenseRadius)
	{
		return true;
	}

	float Range, Focus, Periphery;
	GetVision(S, Range, Focus, Periphery);
	if (Dist > Range)
	{
		return false;
	}
	const float Angle = AngleTo(S, Point);
	if (Angle <= Focus)
	{
		return true;
	}
	if (Angle > Periphery)
	{
		return false;	// dans son dos
	}
	// Vision périphérique : porte de moins en moins loin vers le dos.
	const float T = (Angle - Focus) / (Periphery - Focus);
	return Dist <= Range * FMath::Lerp(1.f, Tuning->PeripheryEdgeRange, T);
}

void UABBattleSubsystem::Perceive(FABSoldier& S)
{
	const UABTroopData* Troop = TroopOf(S);
	const FVector2D Forward = DirFromYaw(S.Facing);

	float Danger = 0.f;
	float NearestDist = FLT_MAX;
	int32 Nearest = INDEX_NONE;
	bool bAllyAhead = false;

	for (const FABSoldier& O : Soldiers)
	{
		if (O.Id == S.Id || !O.IsAlive())
		{
			continue;
		}
		const float Dist = FVector2D::Distance(S.Position, O.Position);

		if (O.Team == S.Team)
		{
			// Un camarade juste devant moi : je ne suis pas au premier rang.
			if (O.IsActive() && Dist < 200.f && FVector2D::DotProduct((O.Position - S.Position) / FMath::Max(Dist, 1.f), Forward) > 0.7f)
			{
				bAllyAhead = true;
			}
			continue;
		}

		if (!CanSee(S, O.Position))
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
			const float Reach = FMath::Max(Troop->Reach, TroopOf(O)->Reach) + 50.f;
			if (Dist <= Reach)
			{
				Danger += Tuning->MeleeDanger;
			}
		}
	}

	S.Threat = Danger;
	Danger += (1.f - S.Morale / 100.f) * Tuning->LowMoraleDanger;
	S.Danger = FMath::Clamp(Danger, 0.f, 1.f);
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
		&& S.Stress < Tuning->ReceptiveStress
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
		if (S.Morale >= Tuning->RallyMorale && S.CalmTimer >= Tuning->RallyDelay)
		{
			S.Act = EABSoldierAct::Hold;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] Un soldat (camp %d) se rallie"), BattleTime, S.Team);
		}
		else
		{
			S.bShieldUp = false;
			S.bPosted = false;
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

	// L'officier : il reste à sa place et ne frappe que si on vient à lui.
	// S'il ne reste plus de combattants, il se bat comme les autres.
	if (S.Place != EABPlace::Fighter && Squad.FightersInRanks > 0)
	{
		// Dans la ligne, juste en retrait.
		S.Goal = Squad.Centroid - TeamForward[S.Team] * Tuning->OfficerSetBack;
		S.Act = EABSoldierAct::Hold;
		S.TargetId = INDEX_NONE;
		if (S.NearestSeenEnemy != INDEX_NONE)
		{
			S.FaceYaw = YawFromDir(Soldiers[S.NearestSeenEnemy].Position - S.Position);
			S.bHasFaceYaw = true;
			if (S.NearestSeenEnemyDist <= TroopOf(S)->Reach + 50.f)
			{
				S.Act = EABSoldierAct::Fight;
				S.TargetId = S.NearestSeenEnemy;
				S.Goal = S.Position;
			}
		}
		return;
	}

	if (IsRanged(S))
	{
		DecideArcher(S, Squad);
	}
	else
	{
		DecideMelee(S, Squad);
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
	S.bShieldUp = TroopOf(S)->ShieldSize > 0.f && bUnderArrows && !S.bRun && S.Act != EABSoldierAct::Fight;
}

void UABBattleSubsystem::DecideMelee(FABSoldier& S, const FABSquadState& Squad)
{
	const UABTroopData* Troop = TroopOf(S);
	const FABSoldier* Enemy = Soldiers.IsValidIndex(S.NearestSeenEnemy) ? &Soldiers[S.NearestSeenEnemy] : nullptr;
	float Dist = S.NearestSeenEnemyDist;
	const float StrikeRange = Troop->Reach + 50.f;

	// Un ennemi qu'il voit charger vers lui ou sa troupe.
	const FABSoldier* Charger = nullptr;
	float ChargerDist = FLT_MAX;
	for (const FABSoldier& O : Soldiers)
	{
		if (O.Team == S.Team || !O.bCharging || !O.IsActive())
		{
			continue;
		}
		const float D = FVector2D::Distance(S.Position, O.Position);
		const FVector2D Heading = DirFromYaw(O.Facing);
		const bool bTowardUs = FVector2D::DotProduct(Heading, (Squad.Centroid - O.Position).GetSafeNormal()) > 0.7f
			|| FVector2D::DotProduct(Heading, (S.Position - O.Position).GetSafeNormal()) > 0.7f;
		if (D < Tuning->ChargeDistance && D < ChargerDist && bTowardUs && CanSee(S, O.Position))
		{
			Charger = &O;
			ChargerDist = D;
		}
	}

	// Moral qui flanche au contact, ou face à une charge : il recule en faisant face.
	if (Charger && S.Morale < Tuning->FallBackMorale)
	{
		Enemy = Charger;
		Dist = ChargerDist;
	}
	if (Enemy && S.Morale < Tuning->FallBackMorale && (Dist < StrikeRange * 2.f || Enemy == Charger))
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

	if (Enemy && Dist <= StrikeRange)
	{
		S.Act = EABSoldierAct::Fight;
		S.bBraced = Charger != nullptr;	// reçoit la charge de pied ferme
		S.TargetId = Enemy->Id;
		S.Goal = Enemy->Position;	// il colle à son adversaire
		S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
		S.bHasFaceYaw = true;
		return;
	}

	// Face à une charge, sans attendre d'ordre : selon son moral.
	if (Charger)
	{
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
			for (const FABSoldier& O : Soldiers)
			{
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

		// Moral haut : il contre-charge.
		if (S.Morale >= Tuning->CounterChargeMorale)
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

	const bool bHold = S.bHearsOfficer && Squad.Shout == EABShout::Hold;
	const bool bPursuable = Enemy && (Enemy->Act != EABSoldierAct::Flee || Dist < Tuning->EngageDistance * 0.3f);
	if (Enemy && bPursuable && Dist < Tuning->EngageDistance && !bHold)
	{
		// Va au contact au pas ; ne court (charge) que si l'officier crie « Chargez ! ».
		S.Act = EABSoldierAct::Engage;
		S.TargetId = Enemy->Id;
		S.Goal = Enemy->Position;
		S.bCharging = S.bHearsOfficer && Squad.Shout == EABShout::Charge && Dist < Tuning->ChargeDistance;
		S.bRun = S.bCharging;
		return;
	}

	S.TargetId = INDEX_NONE;
	if (bHold)
	{
		S.Act = EABSoldierAct::Hold;
		S.Goal = S.Position;
	}
	else
	{
		// Comportement de base de l'homme d'armes : marcher vers la zone ennemie.
		const FVector2D EnemyHome = TeamHome[1 - S.Team];
		if (FVector2D::Distance(S.Position, EnemyHome) > Tuning->ArrivalDistance)
		{
			S.Act = EABSoldierAct::Advance;
			S.Goal = EnemyHome;
		}
		else
		{
			// Arrivé sans voir personne : il s'arrête et regarde autour de lui.
			S.Act = EABSoldierAct::Hold;
			S.Goal = S.Position;
			S.FaceYaw = S.Facing + 60.f;
			S.bHasFaceYaw = true;
		}
	}
	if (Enemy)
	{
		S.FaceYaw = YawFromDir(Enemy->Position - S.Position);
		S.bHasFaceYaw = true;
	}
}

void UABBattleSubsystem::DecideArcher(FABSoldier& S, const FABSquadState& Squad)
{
	const UABTroopData* Troop = TroopOf(S);

	// Un fantassin ennemi trop près : se bat si son moral est haut, sinon s'écarte.
	const FABSoldier* Threat = nullptr;
	float ThreatDist = FLT_MAX;
	for (const FABSoldier& O : Soldiers)
	{
		if (O.Team == S.Team || !O.IsActive() || IsRanged(O))
		{
			continue;
		}
		const float D = FVector2D::Distance(S.Position, O.Position);
		if (D < Tuning->ArcherPersonalDanger && D < ThreatDist && CanSee(S, O.Position))
		{
			Threat = &O;
			ThreatDist = D;
		}
	}
	if (Threat)
	{
		if (ThreatDist <= Troop->Reach + 50.f && S.Morale >= Tuning->ArcherStandMorale)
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

	// « Reculez ! » : l'officier a vu l'infanterie ennemie approcher.
	if (S.bHearsOfficer && Squad.Shout == EABShout::FallBack)
	{
		S.Act = EABSoldierAct::FallBack;
		S.bPosted = false;
		S.TargetId = INDEX_NONE;
		S.Goal = Squad.ShoutPoint + (S.Position - Squad.Centroid);
		S.bRun = true;
		return;
	}

	// Cible : celle que désigne l'officier s'il l'entend, sinon le plus proche qu'il voit à portée.
	auto IsClear = [this, &S](const FABSoldier& Target)
	{
		for (const FABSoldier& Ally : Soldiers)
		{
			if (Ally.Team == S.Team && Ally.IsActive()
				&& FVector2D::Distance(Ally.Position, Target.Position) < Tuning->FriendlyFireClearance)
			{
				return false;
			}
		}
		return true;
	};

	int32 Target = INDEX_NONE;
	if (S.bHearsOfficer && Squad.Shout == EABShout::Shoot && Soldiers.IsValidIndex(Squad.ShoutTargetId))
	{
		const FABSoldier& T = Soldiers[Squad.ShoutTargetId];
		if (T.IsAlive() && FVector2D::Distance(S.Position, T.Position) <= Troop->Range && IsClear(T))
		{
			Target = T.Id;
		}
	}
	if (Target == INDEX_NONE)
	{
		float Best = FLT_MAX;
		for (const FABSoldier& O : Soldiers)
		{
			if (O.Team == S.Team || !O.IsAlive())
			{
				continue;
			}
			const float D = FVector2D::Distance(S.Position, O.Position);
			if (D <= Troop->Range && D < Best && CanSee(S, O.Position) && IsClear(O))
			{
				Best = D;
				Target = O.Id;
			}
		}
	}

	if (Target != INDEX_NONE)
	{
		const FABSoldier& T = Soldiers[Target];
		S.TargetId = Target;
		S.FaceYaw = YawFromDir(T.Position - S.Position);
		S.bHasFaceYaw = true;

		// Il estime ses chances de toucher d'ici. Assez bonnes (ou déjà posté) : il reste et tire.
		S.HitEstimate = EstimateHitChance(S, T);
		if (S.bPosted || S.HitEstimate >= Tuning->ShootThreshold)
		{
			S.Act = EABSoldierAct::Shoot;
			S.bPosted = true;	// il a trouvé sa place : il n'en bouge plus
			S.Goal = S.Position;
			return;
		}
		// Sinon il se rapproche au plus vite, avec une volée de temps en temps.
		S.Act = EABSoldierAct::Advance;
		S.Goal = S.Position + (T.Position - S.Position).GetSafeNormal() * 1000.f;
		return;
	}

	// Rien à tirer : il reste à sa place de tir s'il en a une, sinon avec sa troupe, face à l'ennemi.
	S.Act = EABSoldierAct::Hold;
	S.TargetId = INDEX_NONE;
	S.Goal = S.bPosted ? S.Position : Squad.Home + (S.Position - Squad.Centroid);
	if (Soldiers.IsValidIndex(S.NearestSeenEnemy))
	{
		S.FaceYaw = YawFromDir(Soldiers[S.NearestSeenEnemy].Position - S.Position);
		S.bHasFaceYaw = true;
	}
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

	// Ce que voit l'officier (vision large, peu touchée par la tension).
	const FABSoldier* NearestInfantry = nullptr;
	const FABSoldier* NearestAny = nullptr;
	float NearestInfantryDist = FLT_MAX;
	float NearestAnyDist = FLT_MAX;
	for (const FABSoldier& O : Soldiers)
	{
		if (O.Team == Squad.Team || !O.IsActive() || !CanSee(Officer, O.Position))
		{
			continue;
		}
		const float D = FVector2D::Distance(Squad.Centroid, O.Position);
		if (D < NearestAnyDist) { NearestAnyDist = D; NearestAny = &O; }
		if (!IsRanged(O) && D < NearestInfantryDist) { NearestInfantryDist = D; NearestInfantry = &O; }
	}

	bool bSomeoneFighting = false;
	bool bUnderArrows = false;
	for (int32 Id : Squad.Members)
	{
		bSomeoneFighting |= Soldiers[Id].Act == EABSoldierAct::Fight;
		bUnderArrows |= Soldiers[Id].IsActive() && Soldiers[Id].ArrowAlertTimer > 0.f;
	}

	const EABShout Before = Squad.Shout;
	EABShout Shout = EABShout::Hold;
	if (bRanged)
	{
		if (NearestInfantry && NearestInfantryDist < Tuning->ArcherDangerDistance)
		{
			Shout = EABShout::FallBack;
			Squad.ShoutDir = (Squad.Centroid - NearestInfantry->Position).GetSafeNormal();
		}
		else if (NearestAny && NearestAnyDist <= Troop->Range)
		{
			Shout = EABShout::Shoot;
			Squad.ShoutTargetId = NearestAny->Id;
		}
	}
	else
	{
		if (bSomeoneFighting && Squad.AverageMorale < Tuning->OrderedFallBackMorale)
		{
			Shout = EABShout::FallBack;
			Squad.ShoutDir = NearestAny ? (Squad.Centroid - NearestAny->Position).GetSafeNormal() : -TeamForward[Squad.Team];
		}
		else if (NearestAny && NearestAnyDist < Tuning->ChargeDistance && Squad.AverageMorale >= Tuning->ChargeMorale)
		{
			Shout = EABShout::Charge;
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
				Shout = EABShout::Tighten;
			}
		}
		else
		{
			Shout = EABShout::Advance;
		}
	}

	// Il ne change pas d'avis à chaque instant : un ordre tient un moment, sauf pour faire reculer.
	Squad.ShoutAge += Tuning->ShoutInterval;
	if (Shout != Before && Before != EABShout::None && Shout != EABShout::FallBack && Squad.ShoutAge < Tuning->MinShoutTime)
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
// Tension et moral
// =====================================================================

void UABBattleSubsystem::UpdateStress(FABSoldier& S, float Dt)
{
	const float Brake = 1.f - S.Experience * Tuning->ExperienceStress;
	if (S.Danger > S.Stress)
	{
		S.Stress = FMath::Min(S.Danger, S.Stress + Tuning->StressRise * Brake * Dt);
	}
	else
	{
		S.Stress = FMath::Max(S.Danger, S.Stress - Tuning->StressFall * Dt);
	}
	S.Stress = FMath::Clamp(S.Stress + S.StressImpulse * Brake, 0.f, 1.f);
	S.StressImpulse = 0.f;
	S.ArrowAlertTimer = FMath::Max(0.f, S.ArrowAlertTimer - Dt);
}

float UABBattleSubsystem::BaseMorale(const FABSoldier& S) const
{
	return TroopOf(S)->BaseMorale + (S.Place == EABPlace::Officer ? 10.f : 0.f);
}

void UABBattleSubsystem::LoseMorale(FABSoldier& S, float Amount)
{
	const float Damping = 1.f - S.Experience * Tuning->ExperienceMorale;
	S.Morale = FMath::Clamp(S.Morale - Amount * Damping, 0.f, 100.f);
}

void UABBattleSubsystem::Witness(const FABSoldier& Subject, float AllyMorale, float EnemyMorale)
{
	// Ceux qui voient la scène en sont affectés.
	for (FABSoldier& O : Soldiers)
	{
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
			LoseMorale(O, AllyMorale * Closeness);
		}
		else
		{
			O.Morale = FMath::Min(BaseMorale(O), O.Morale + EnemyMorale);
		}
	}
}

void UABBattleSubsystem::StartFleeing(FABSoldier& S)
{
	S.Act = EABSoldierAct::Flee;
	S.TargetId = INDEX_NONE;
	S.Goal = FleePoint(S);
	S.bRun = true;
	S.bBackward = false;
	S.bHasFaceYaw = false;
	S.CalmTimer = 0.f;
	UE_LOG(LogAutoBattler, Verbose, TEXT("[%.1f s] Un soldat (camp %d) s'enfuit"), BattleTime, S.Team);
	// La peur se voit et se propage.
	Witness(S, Tuning->AllyFleeMorale, 0.f);
}

void UABBattleSubsystem::UpdateMorale(FABSoldier& S, float Dt)
{
	// Au calme = aucun ennemi menaçant en vue (le moral bas, lui, ne compte pas).
	S.CalmTimer = S.Threat < 0.1f ? S.CalmTimer + Dt : 0.f;
	const float Base = BaseMorale(S);

	if (S.Act == EABSoldierAct::Flee)
	{
		if (S.CalmTimer >= Tuning->RallyDelay)
		{
			// Son officier, s'il tient encore, le rappelle.
			const FABSquadState& FleeSquad = Squads[S.SquadId];
			const bool bOfficerCalls = Soldiers.IsValidIndex(FleeSquad.OfficerId) && FleeSquad.OfficerId != S.Id
				&& Soldiers[FleeSquad.OfficerId].IsActive()
				&& FVector2D::Distance(Soldiers[FleeSquad.OfficerId].Position, S.Position) <= Tuning->VoiceRange;
			S.Morale = FMath::Min(Base, S.Morale + Tuning->FleeingRecovery * (bOfficerCalls ? Tuning->OfficerRallyFactor : 1.f) * Dt);
		}
		return;
	}

	// Ce qui redonne du courage, jusqu'au moral de base.
	const FABSquadState& Squad = Squads[S.SquadId];
	float Gain = 0.f;
	if (S.bHearsOfficer)
	{
		Gain += Tuning->OfficerSupport;
	}
	int32 Crowd = 0;
	for (int32 Id : Squad.Members)
	{
		const FABSoldier& Mate = Soldiers[Id];
		if (Id != S.Id && Mate.IsActive() && FVector2D::Distance(Mate.Position, S.Position) < Tuning->CrowdRadius)
		{
			++Crowd;
		}
	}
	if (Crowd >= 3)
	{
		Gain += Tuning->CrowdSupport;
	}
	if (S.CalmTimer >= Tuning->CalmDelay)
	{
		Gain += Tuning->CalmRecovery;
	}
	if (S.Morale < Base)
	{
		S.Morale = FMath::Min(Base, S.Morale + Gain * Dt);	// le soutien ne fait pas dépasser le moral de base
	}

	// Débordé : plus d'ennemis que de camarades autour de soi.
	int32 LocalAllies = 0;
	int32 LocalEnemies = 0;
	for (const FABSoldier& O : Soldiers)
	{
		if (O.Id != S.Id && O.IsActive() && FVector2D::Distance(O.Position, S.Position) < Tuning->LocalRadius)
		{
			(O.Team == S.Team ? LocalAllies : LocalEnemies)++;
		}
	}
	if (LocalEnemies > LocalAllies + 1)
	{
		LoseMorale(S, Tuning->OutnumberedMorale * (LocalEnemies - LocalAllies - 1) * Dt);
	}

	if (S.Morale < S.FleeThreshold)
	{
		StartFleeing(S);
		return;
	}

	// Départs isolés : un blessé ou un soldat à bout de nerfs peut lâcher pied seul.
	if (S.Place == EABPlace::Fighter && S.IsActive() && S.Morale < Tuning->LeaveMorale)
	{
		const float Wounds = 1.f - S.HitPoints / FMath::Max(TroopOf(S)->HitPoints, 1.f);
		const float Nerves = FMath::Max(0.f, S.Stress - Tuning->LeaveStress) / FMath::Max(1.f - Tuning->LeaveStress, 0.01f);
		const float Shaken = FMath::Clamp((Tuning->LeaveMorale - S.Morale) / FMath::Max(Tuning->LeaveMorale - Tuning->FleeMorale, 1.f), 0.f, 1.f);
		if (Rng.FRand() < Tuning->LeaveRate * (Wounds + Nerves) * Shaken * Dt)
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

	// 1. Vers son but.
	FVector2D Desired = FVector2D::ZeroVector;
	const FVector2D ToGoal = S.Goal - S.Position;
	const float GoalDist = ToGoal.Size();
	if (GoalDist > 30.f)
	{
		Desired = ToGoal / GoalDist * FMath::Min(1.f, GoalDist / 100.f);
	}
	if (S.Act == EABSoldierAct::Fight)
	{
		// En mêlée on ne fait que quelques pas.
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

	// 3. On ne se marche pas dessus (amis comme ennemis ; les morts sont enjambés).
	for (const FABSoldier& O : Soldiers)
	{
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

	// Vitesse.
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
		// Jambe blessée : il boite. Sonné : il titube.
		Speed *= 1.f - FMath::Min(S.Wound(EABBodyZone::Legs) * Tuning->LegSlow, Tuning->MaxLegSlow);
		if (S.StunTimer > 0.f)
		{
			Speed *= Tuning->StunSpeed;
		}
		const FVector2D Dir = Desired.GetSafeNormal();
		if (!S.bBackward && S.Act != EABSoldierAct::Fight)
		{
			S.Facing = FMath::FixedTurn(S.Facing, YawFromDir(Dir), Tuning->TurnRate * Dt);
		}
		S.Position += Dir * Speed * Dt;
	}
	if (S.bHasFaceYaw && (Speed <= 0.f || S.bBackward || S.Act == EABSoldierAct::Fight || S.Act == EABSoldierAct::Advance))
	{
		S.Facing = FMath::FixedTurn(S.Facing, S.FaceYaw, Tuning->TurnRate * Dt);
	}
	S.Facing = FMath::UnwindDegrees(S.Facing);
	S.Speed = Speed;
	S.SteadyTime = Speed > 10.f ? 0.f : S.SteadyTime + Dt;
}

// =====================================================================
// Combat
// =====================================================================

void UABBattleSubsystem::Melee(FABSoldier& S, float Dt)
{
	const UABTroopData* Troop = TroopOf(S);
	S.AttackTimer = FMath::Max(0.f, S.AttackTimer - Dt);
	if (S.AttackTimer > 0.f || S.StunTimer > 0.f)	// sonné : il ne frappe pas
	{
		return;
	}

	// Frappe sa cible si elle est à portée, sinon l'ennemi le plus proche à portée.
	const float StrikeRange = Troop->Reach + 50.f;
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
		for (FABSoldier& O : Soldiers)
		{
			if (O.Team != S.Team && O.IsAlive())
			{
				const float D = FVector2D::Distance(S.Position, O.Position);
				if (D <= Best && CanSee(S, O.Position))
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
		for (FABSoldier& O : Soldiers)
		{
			if (O.Team != S.Team && O.Act == EABSoldierAct::Down && FVector2D::Distance(S.Position, O.Position) <= StrikeRange)
			{
				S.AttackTimer = Troop->AttackInterval * Rng.FRandRange(0.8f, 1.2f);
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

	S.AttackTimer = Troop->AttackInterval * Rng.FRandRange(0.8f, 1.2f);
	Strike(S, *Target);
}

void UABBattleSubsystem::Strike(FABSoldier& A, FABSoldier& D)
{
	const UABTroopData* TA = TroopOf(A);
	const UABTroopData* TD = TroopOf(D);

	// Un coup qu'on ne voit pas venir (flanc, dos, fuite) est bien plus dur à parer.
	const bool bUnseen = !CanSee(D, A.Position, /*bWithSense*/ false);
	float Defense = TD->MeleeDefense;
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
	// Bras blessé : frappe et pare moins bien. Sonné : se défend mal.
	Defense *= ArmFactor(D);
	if (D.StunTimer > 0.f)
	{
		Defense *= Tuning->StunDefense;
	}
	float Attack = TA->MeleeAttack * ArmFactor(A);
	if (A.bCharging)
	{
		Attack += TA->ChargeBonus;
		A.bCharging = false;	// l'élan est passé après le premier coup
		if (D.bBraced)
		{
			Defense *= Tuning->BracedDefense;
		}
	}
	const float HitChance = Attack / FMath::Max(Attack + Defense, 0.1f);

	if (Rng.FRand() < HitChance)
	{
		// Le coup porte. Où ? Selon l'arme, l'expérience (qui vise le point faible) et le hasard.
		const FABWeaponStats& Weapon = MeleeWeapon(A);
		FABHit Hit;
		Hit.Zone = ChooseMeleeZone(A, D, Weapon);
		Hit.bUnseen = bUnseen;
		Hit.GapFactor = 0.5f + A.Experience + Weapon.GapSkill;

		// Quel coup ? Un expérimenté (chance = son expérience) choisit celui qui passe le mieux l'armure de cette zone,
		// sinon c'est un des coups de son arme, au hasard.
		TArray<EABDamageType, TInlineAllocator<3>> Types;
		for (int32 T = 0; T < ABDamageTypeCount; ++T)
		{
			if (Weapon.Damage[T] > 0.f) { Types.Add(static_cast<EABDamageType>(T)); }
		}
		if (Types.Num() == 0)
		{
			return;
		}
		Hit.Type = Types[Rng.RandRange(0, Types.Num() - 1)];
		if (Types.Num() > 1 && Rng.FRand() < A.Experience)
		{
			float Best = -BIG_NUMBER;
			for (EABDamageType T : Types)
			{
				const float Through = Weapon.Damage[static_cast<int32>(T)] - ABEquipment::Protection(D.Armor, Hit.Zone, T);
				if (Through > Best) { Best = Through; Hit.Type = T; }
			}
		}
		Hit.Damage = Weapon.Damage[static_cast<int32>(Hit.Type)] * Rng.FRandRange(0.8f, 1.2f);
		ApplyDamage(D, Hit);
		return;
	}
	// Paré : ça fait quand même peur.
	D.StressImpulse += Tuning->HitStress * 0.5f;
}

bool UABBattleSubsystem::ApplyDamage(FABSoldier& V, const FABHit& Hit)
{
	if (!V.IsAlive())
	{
		return false;
	}
	const int32 Type = static_cast<int32>(Hit.Type);

	// L'armure de la zone, couche par couche, de l'extérieur (plates) vers l'intérieur (gambison).
	// Chaque couche retire une part fixe (selon le matériau et le type de coup, × son état) et s'use de ce qu'elle arrête.
	// Un coup peut trouver un défaut (aisselle, visière, articulation) et passer sous une couche rigide.
	float Remaining = Hit.Damage;
	float BluntStopped = 0.f;
	for (int32 i = V.Armor.Num() - 1; i >= 0 && Remaining > 0.f; --i)
	{
		FABArmorLayer& Layer = V.Armor[i];
		if (Layer.Zone != Hit.Zone || Layer.Integrity <= 0.f)
		{
			continue;
		}
		const FABMaterialStats& Mat = ABEquipment::GetMaterial(Layer.Material);
		const float GapChance = Mat.GapChance * (Hit.Type == EABDamageType::Thrust ? 1.f : Tuning->GapNonThrust) * Hit.GapFactor;
		if (GapChance > 0.f && Rng.FRand() < GapChance)
		{
			continue;	// passé par le défaut : cette couche n'arrête rien
		}
		const float Stopped = FMath::Min(Remaining, Mat.Reduction[Type] * Layer.Integrity);
		Remaining -= Stopped;
		Layer.Integrity = FMath::Max(0.f, Layer.Integrity - Stopped * Mat.WearPerPoint);
		if (Hit.Type == EABDamageType::Blunt)
		{
			BluntStopped += Stopped;
		}
	}

	const float MaxHP = FMath::Max(TroopOf(V)->HitPoints, 1.f);
	const float Damage = FMath::Max(0.f, Remaining) * ZoneDamage(Hit.Zone);

	// Coup à la tête : sonné, même à travers le casque si c'est contondant.
	if (Hit.Zone == EABBodyZone::Head)
	{
		const float Shock = Damage + BluntStopped * Tuning->BluntStunThrough;
		V.StunTimer = FMath::Max(V.StunTimer, Shock / MaxHP * Tuning->HeadStun);
	}

	if (Damage <= 0.f)
	{
		// Arrêté par l'armure : ça secoue quand même.
		V.StressImpulse += Tuning->HitStress * 0.5f;
		return false;
	}

	V.HitPoints -= Damage;
	V.ZoneWound[static_cast<int32>(Hit.Zone)] += Damage / MaxHP;
	// Une plaie de taille ou d'estoc saigne ; le contondant, non.
	if (Hit.Type == EABDamageType::Cut)
	{
		V.BleedRate += Damage * Tuning->CutBleed;
	}
	else if (Hit.Type == EABDamageType::Thrust)
	{
		V.BleedRate += Damage * Tuning->ThrustBleed;
	}

	V.StressImpulse += Tuning->HitStress + (Hit.bUnseen ? Tuning->UnseenHitStress : 0.f);
	// Le moral baisse d'autant plus que la blessure est grave.
	const float Severity = FMath::Clamp(Damage / (MaxHP * Tuning->WoundReference), 0.3f, 2.f);
	LoseMorale(V, Tuning->WoundedMorale * Severity + (Hit.bUnseen ? Tuning->UnseenHitMorale : 0.f));
	UE_LOG(LogAutoBattler, VeryVerbose, TEXT("[%.1f s] Soldat %d touché (%s, %s) : %.0f dégâts, saigne %.1f PV/s"),
		BattleTime, V.Id, ABEquipment::ZoneName(Hit.Zone), ABEquipment::DamageTypeName(Hit.Type), Damage, V.BleedRate);
	if (V.HitPoints <= 0.f)
	{
		Fall(V);
	}
	return true;
}

void UABBattleSubsystem::Fall(FABSoldier& V)
{
	// À terre, hors de combat. Il survivra à la bataille, sauf si on l'achève.
	V.HitPoints = 0.f;
	V.Act = EABSoldierAct::Down;
	V.Speed = 0.f;
	V.BleedRate = 0.f;
	V.StunTimer = 0.f;
	V.TargetId = INDEX_NONE;
	V.bShieldUp = false;
	Witness(V, Tuning->AllyDeathMorale, Tuning->EnemyDeathMorale);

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
				LoseMorale(Mate, Tuning->OfficerDeathMorale);
			}
		}
	}
}

void UABBattleSubsystem::UpdateWounds(FABSoldier& S, float Dt)
{
	S.StunTimer = FMath::Max(0.f, S.StunTimer - Dt);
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

const FABWeaponStats& UABBattleSubsystem::MeleeWeapon(const FABSoldier& S) const
{
	auto HasMelee = [](const FABWeaponStats* W)
	{
		return W && (W->Damage[0] > 0.f || W->Damage[1] > 0.f || W->Damage[2] > 0.f);
	};
	const FABWeaponStats* Main = ABEquipment::FindWeapon(TroopOf(S)->MainWeapon);
	if (HasMelee(Main))
	{
		return *Main;
	}
	const FABWeaponStats* Side = ABEquipment::FindSidearm(S.Sidearm);
	if (HasMelee(Side))
	{
		return *Side;
	}
	return *ABEquipment::FindWeapon(TEXT("Poings"));
}

EABBodyZone UABBattleSubsystem::ChooseMeleeZone(const FABSoldier& A, const FABSoldier& D, const FABWeaponStats& Weapon)
{
	// Son coup principal (celui qui fait le plus de dégâts) : c'est contre lui qu'il juge l'armure d'en face.
	int32 MainType = 0;
	for (int32 T = 1; T < ABDamageTypeCount; ++T)
	{
		if (Weapon.Damage[T] > Weapon.Damage[MainType]) { MainType = T; }
	}
	const float Base[ABZoneCount] = { Tuning->HeadWeight, Tuning->TorsoWeight, Tuning->ArmsWeight, Tuning->LegsWeight };
	float Protection[ABZoneCount];
	float MaxProtection = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		Protection[Z] = ABEquipment::Protection(D.Armor, static_cast<EABBodyZone>(Z), static_cast<EABDamageType>(MainType));
		MaxProtection = FMath::Max(MaxProtection, Protection[Z]);
	}
	// Poids = base × préférence de l'arme × (1 + expérience × visée × faiblesse de la zone), puis tirage au hasard.
	float Weights[ABZoneCount];
	float Sum = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		const float Weakness = MaxProtection > 0.f ? 1.f - Protection[Z] / MaxProtection : 0.f;
		Weights[Z] = Base[Z] * Weapon.ZoneBias[Z] * (1.f + A.Experience * Tuning->AimWeakSpot * Weakness);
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

float UABBattleSubsystem::ZoneDamage(EABBodyZone Zone) const
{
	switch (Zone)
	{
	case EABBodyZone::Head: return Tuning->HeadDamage;
	case EABBodyZone::Arms: return Tuning->ArmsDamage;
	case EABBodyZone::Legs: return Tuning->LegsDamage;
	default: return Tuning->TorsoDamage;
	}
}

float UABBattleSubsystem::ArmFactor(const FABSoldier& S) const
{
	return 1.f - FMath::Min(S.Wound(EABBodyZone::Arms) * Tuning->ArmWeakness, Tuning->MaxArmWeakness);
}

void UABBattleSubsystem::Shoot(FABSoldier& S, float Dt)
{
	// En marche vers une meilleure place, il s'arrête de temps en temps pour tirer.
	const bool bVolleyOnTheWay = S.Act == EABSoldierAct::Advance;
	if (!IsRanged(S) || (S.Act != EABSoldierAct::Shoot && !bVolleyOnTheWay) || !Soldiers.IsValidIndex(S.TargetId))
	{
		return;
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
	if (bVolleyOnTheWay && Rng.FRand() >= Tuning->ArcVolleyChance)
	{
		S.ReloadTimer = 1.f;	// il continue d'avancer et y repensera un peu plus tard
		return;
	}
	if (!Launch(S, T))
	{
		S.ReloadTimer = 1.f;	// des camarades sur la trajectoire : il attend
		return;
	}
	if (bVolleyOnTheWay)
	{
		S.PauseTimer = Tuning->ArcVolleyPause;
	}

	// Un archer immobile depuis un moment s'est posé : il tire plus vite.
	const float Steady = FMath::Clamp(S.SteadyTime / FMath::Max(Tuning->SteadyTime, 0.1f), 0.f, 1.f);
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
	const UABTroopData* Troop = TroopOf(S);
	if (!Troop || Troop->ShieldSize <= 0.f || !S.IsAlive() || S.Act == EABSoldierAct::Flee)
	{
		return false;
	}
	const FVector2D Dir = DirFromYaw(S.Facing);
	OutHalfSize = Troop->ShieldSize;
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

bool UABBattleSubsystem::SegmentHitsShield(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const
{
	FVector Center, Normal;
	float Half;
	if (!GetShield(O, Center, Normal, Half))
	{
		return false;
	}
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

bool UABBattleSubsystem::SegmentHitsBody(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const
{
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

float UABBattleSubsystem::AimSpread(const FABSoldier& S, bool bAssumeSteady) const
{
	const float Steady = bAssumeSteady ? 1.f : FMath::Clamp(S.SteadyTime / FMath::Max(Tuning->SteadyTime, 0.1f), 0.f, 1.f);
	const float Spread = TroopOf(S)->AimSpread
		* (1.f + S.Stress * Tuning->StressSpread)
		* (1.f - S.Experience * Tuning->ExperienceSpread)
		* (1.f - Steady * Tuning->SteadySpread)
		* (1.f + S.Wound(EABBodyZone::Arms) * Tuning->ArmAimSpread);	// bras blessé : il tremble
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

int32 UABBattleSubsystem::TraceFlight(const FABSoldier& S, float Yaw, float Pitch, int32 OnlyTargetId, bool& bOutShield) const
{
	bOutShield = false;
	FVector Pos(S.Position, LaunchHeight);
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
			for (const FABSoldier& O : Soldiers)
			{
				if (O.Id != S.Id && O.IsAlive() && O.Act != EABSoldierAct::Gone && FVector2D::Distance(O.Position, Mid) < Reach)
				{
					Test(O);
				}
			}
		}
		if (Hit != INDEX_NONE)
		{
			bOutShield = bShield;
			return Hit;
		}
		if (Pos.Z <= 0.f)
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
	if (!SolvePitch(S, Dist, BodyHeight(Target) * 0.6f, false, Pitch))
	{
		return 0.f;
	}
	const float Yaw = YawFromDir(Target.Position - S.Position);
	const float Spread = AimSpread(S, /*bAssumeSteady*/ true);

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
	return Chance;
}

bool UABBattleSubsystem::Launch(FABSoldier& S, const FABSoldier& Target)
{
	const UABTroopData* Troop = TroopOf(S);
	// Il vise un peu devant une cible qui marche.
	const FVector2D TargetVel = (Target.Position - Target.PrevPosition) / StepSeconds;
	const float Dist0 = FVector2D::Distance(S.Position, Target.Position);
	const FVector2D Aim = Target.Position + TargetVel * (Dist0 / FMath::Max(Troop->ProjectileSpeed, 1.f)) * 1.1f;
	const float Dist = FVector2D::Distance(S.Position, Aim);
	const float Yaw = YawFromDir(Aim - S.Position);
	const float TargetZ = BodyHeight(Target) * 0.6f;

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
	const float Spread = AimSpread(S, /*bAssumeSteady*/ false);
	const float FinalYaw = Yaw + Gaussian(Rng) * Spread;
	const float FinalPitch = Pitch + Gaussian(Rng) * Spread;

	FABProjectile P;
	P.Position = FVector(S.Position, LaunchHeight);
	P.PrevPosition = P.Position;
	P.Velocity = FRotator(FinalPitch, FinalYaw, 0.f).Vector() * Troop->ProjectileSpeed;
	P.Mass = Troop->ProjectileMass;
	P.ShooterId = S.Id;
	P.ShooterSquadId = S.SquadId;
	P.Team = S.Team;
	P.Origin = S.Position;
	Projectiles.Add(P);
	return true;
}

void UABBattleSubsystem::UpdateProjectiles(float Dt)
{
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
					P.Position = FVector(Holder.Position + FVector2D(P.StuckOffset.X, P.StuckOffset.Y), FMath::Min(P.StuckOffset.Z, 30.f));
					P.StuckInId = INDEX_NONE;
				}
				else
				{
					P.Position = FVector(Holder.Position, 0.f) + P.StuckOffset;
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
			for (FABSoldier& O : Soldiers)
			{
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
			if (To.Z <= 0.f)
			{
				GroundT = From.Z / FMath::Max(From.Z - To.Z, KINDA_SMALL_NUMBER);
			}

			if (Hit && BestT <= GroundT)
			{
				P.Position = From + (To - From) * BestT;
				P.Velocity = Vel;
				P.bFlying = false;
				P.StuckInId = Hit->Id;
				P.StuckOffset = P.Position - FVector(Hit->Position, 0.f);
				ProjectileImpact(P, bShield ? nullptr : Hit);
			}
			else if (GroundT <= 1.f)
			{
				P.Position = From + (To - From) * GroundT;
				P.Position.Z = 0.f;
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
	// Les flèches qui tombent autour font monter la tension, et lever les boucliers.
	const FVector2D Where(P.Position.X, P.Position.Y);
	for (FABSoldier& O : Soldiers)
	{
		if (O.IsAlive() && FVector2D::Distance(O.Position, Where) < Tuning->ArrowNearRadius)
		{
			O.StressImpulse += Tuning->ArrowNearStress;
			O.ArrowAlertTimer = Tuning->ShieldAlertTime;
		}
	}

	bool bWounded = false;
	if (Victim && Victim->IsAlive())
	{
		// Dégâts selon le poids et la vitesse à l'impact (énergie, en joules), puis l'armure en retire sa part.
		const float SpeedMs = P.Velocity.Size() / 100.f;
		const float Energy = 0.5f * P.Mass * SpeedMs * SpeedMs;
		FABHit Hit;
		Hit.Damage = Energy * Tuning->DamagePerJoule;
		Hit.Type = EABDamageType::Thrust;
		Hit.bUnseen = !CanSee(*Victim, P.Origin, /*bWithSense*/ false);
		Hit.GapFactor = 0.5f;	// une flèche ne vise pas les défauts : elle les trouve par chance
		// La zone dépend de la hauteur où la flèche entre dans le corps.
		const float Rel = P.Position.Z / FMath::Max(BodyHeight(*Victim), 1.f);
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

void UABBattleSubsystem::UpdateSquads()
{
	for (FABSquadState& Squad : Squads)
	{
		FVector2D Sum = FVector2D::ZeroVector;
		FVector2D FighterSum = FVector2D::ZeroVector;
		float MoraleSum = 0.f;
		float StressSum = 0.f;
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
			MoraleSum += S.Morale;
			StressSum += S.Stress;
		}
		if (Squad.InRanks > 0)
		{
			// Le centre des combattants : l'officier se place par rapport à lui.
			Squad.Centroid = Squad.FightersInRanks > 0 ? FighterSum / Squad.FightersInRanks : Sum / Squad.InRanks;
			Squad.AverageMorale = MoraleSum / Squad.InRanks;
			Squad.AverageStress = StressSum / Squad.InRanks;
		}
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
