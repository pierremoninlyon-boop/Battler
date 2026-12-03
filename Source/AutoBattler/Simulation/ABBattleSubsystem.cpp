#include "Simulation/ABBattleSubsystem.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABBehaviorTuning.h"
#include "Data/ABTroopData.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABFormation.h"
#include "Visual/ABSquadActor.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"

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

	// Tourne un vecteur local (X = avant, Y = côté) dans le repère monde.
	FVector2D LocalToWorld(const FVector2D& Local, float YawDeg)
	{
		const FVector2D F = DirFromYaw(YawDeg);
		const FVector2D R(-F.Y, F.X);
		return F * Local.X + R * Local.Y;
	}

	FVector2D WorldToLocal(const FVector2D& World, float YawDeg)
	{
		const FVector2D F = DirFromYaw(YawDeg);
		const FVector2D R(-F.Y, F.X);
		return FVector2D(FVector2D::DotProduct(World, F), FVector2D::DotProduct(World, R));
	}

	const FGameplayTag& CavalryTag()
	{
		static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(TEXT("Troop.Cavalry")));
		return Tag;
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
	NextId = 0;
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

	// Les ordres « suivre » désignent une escouade par son index dans le preset : on le traduit en Id.
	const int32 FirstId = NextId;
	int32 Count = 0;

	for (int32 Index = 0; Index < Army->Squads.Num(); ++Index)
	{
		const FABSquadSpawn& Spawn = Army->Squads[Index];
		if (!Spawn.Troop)
		{
			continue;
		}

		FABSquadState S;
		S.Id = NextId++;
		S.Team = Team;
		S.Troop = Spawn.Troop;
		S.GivenOrders = Spawn.bUseDefaultOrders ? Spawn.Troop->DefaultOrders : Spawn.Orders;
		S.ActiveOrders = S.GivenOrders;
		S.Alive = Spawn.Troop->Soldiers;
		S.StartAlive = S.Alive;
		S.Morale = Spawn.Troop->BaseMorale;
		S.Experience = Spawn.Troop->BaseExperience;
		S.AmmoLeft = Spawn.Troop->Ammo;
		S.Mode = EABSquadMode::Deployed;
		S.bHasOfficer = Spawn.bHasOfficer;
		S.bOfficerAlive = Spawn.bHasOfficer;

		// Position relative à la zone -> position monde (2D).
		const FVector World = ZoneTransform.TransformPosition(FVector(Spawn.Position.X, Spawn.Position.Y, 0.f));
		S.Position = FVector2D(World.X, World.Y);
		S.Facing = ZoneYaw + Spawn.Facing;
		S.Anchor = S.Position;

		// « Avancer vers X » : X est relatif à la zone. Zéro = vers l'ennemi.
		if (S.GivenOrders.Location.IsNearlyZero())
		{
			S.bAdvanceTowardEnemy = true;
		}
		else
		{
			const FVector Target = ZoneTransform.TransformPosition(FVector(S.GivenOrders.Location.X, S.GivenOrders.Location.Y, 0.f));
			S.AdvanceTarget = FVector2D(Target.X, Target.Y);
		}

		// « Suivre » : on retient l'index du preset, traduit plus bas quand toutes les escouades existent.
		S.FollowSquadId = (S.GivenOrders.FollowSquadIndex != INDEX_NONE) ? FirstId + S.GivenOrders.FollowSquadIndex : INDEX_NONE;

		// Vérifie que le bloc tient dans la zone (avertissement seulement).
		const FVector2D Half = ABFormation::HalfExtent(S.ActiveOrders.Formation, S.Alive, S.Troop->Files, S.Troop->Spacing);
		if (!Zone->ContainsFootprint(S.Position, Half, S.Facing))
		{
			UE_LOG(LogAutoBattler, Warning, TEXT("L'escouade %d (%s) dépasse de sa zone de déploiement"),
				S.Id, *S.Troop->DisplayName.ToString());
		}

		Squads.Add(S);

		// Le visuel.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AABSquadActor* Visual = GetWorld()->SpawnActor<AABSquadActor>(AABSquadActor::StaticClass(),
			FVector(S.Position, Zone->GetActorLocation().Z), FRotator(0.f, S.Facing, 0.f), Params);
		if (Visual)
		{
			Visual->Init(S.Id, Team);
			Visuals.Add(Visual);
		}
		++Count;
	}

	// Place de chaque suiveur dans le repère du chef, pour qu'elle tourne avec lui.
	for (int32 i = FirstId; i < NextId; ++i)
	{
		FABSquadState& S = Squads[i];
		const FABSquadState* Leader = GetSquad(S.FollowSquadId);
		if (!Leader || Leader->Team != Team || Leader->Id == S.Id)
		{
			S.FollowSquadId = INDEX_NONE;
			continue;
		}
		S.FollowOffset = WorldToLocal(S.Position - Leader->Position, Leader->Facing);
	}

	UE_LOG(LogAutoBattler, Log, TEXT("Équipe %d : %d escouades déployées"), Team, Count);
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
	for (FABSquadState& S : Squads)
	{
		if (S.Mode == EABSquadMode::Deployed)
		{
			S.Mode = EABSquadMode::Steady;
			// Décalage des premières décisions : toutes les escouades ne réagissent pas au même instant.
			S.DecisionTimer = Rng.FRandRange(0.f, Tuning->DecisionInterval);
			S.ObedienceTimer = 0.f;
		}
	}
	bRunning = true;
	UE_LOG(LogAutoBattler, Log, TEXT("Bataille lancée, graine %d"), Seed);
}

const FABSquadState* UABBattleSubsystem::FindSquad(int32 Id) const
{
	return GetSquad(Id);
}

FABSquadState* UABBattleSubsystem::GetSquad(int32 Id)
{
	// Les Id sont attribués dans l'ordre : Id == index dans le tableau.
	return Squads.IsValidIndex(Id) ? &Squads[Id] : nullptr;
}

const FABSquadState* UABBattleSubsystem::GetSquad(int32 Id) const
{
	return Squads.IsValidIndex(Id) ? &Squads[Id] : nullptr;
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

	// 1. Décisions, à intervalle régulier (temps de réaction).
	for (FABSquadState& S : Squads)
	{
		if (!S.IsStanding())
		{
			continue;
		}
		S.DecisionTimer -= Dt;
		if (S.DecisionTimer <= 0.f)
		{
			S.DecisionTimer += Tuning->DecisionInterval;
			Decide(S);
		}
	}

	// 2. Déplacements. Les contacts du pas précédent servent à savoir qui est bloqué en mêlée.
	for (FABSquadState& S : Squads)
	{
		if (S.IsAlive())
		{
			Move(S, Dt);
		}
	}
	SeparateSquads();
	UpdateContacts();

	// 3. Tirs.
	for (FABSquadState& S : Squads)
	{
		if (S.IsAlive())
		{
			Shoot(S, Dt);
		}
	}

	// 4. Mêlées (charges comprises).
	ResolveMelee(Dt);

	// 5. Pertes, moral, changements d'état.
	for (FABSquadState& S : Squads)
	{
		if (S.IsAlive())
		{
			ApplyLosses(S, Dt);
		}
	}
	for (FABSquadState& S : Squads)
	{
		if (S.IsAlive())
		{
			UpdateMorale(S, Dt);
			UpdateMode(S, Dt);
		}
	}

	// 6. Fin de bataille.
	if (!bOver)
	{
		CheckEnd();
	}
}

// =====================================================================
// Décisions
// =====================================================================

void UABBattleSubsystem::Decide(FABSquadState& S)
{
	S.ObedienceTimer -= Tuning->DecisionInterval;
	if (S.ObedienceTimer <= 0.f)
	{
		S.ObedienceTimer = Tuning->ObedienceInterval;
		UpdateObedience(S);
	}

	ApplyOfficerRules(S);
	ChooseTarget(S);
}

void UABBattleSubsystem::UpdateObedience(FABSquadState& S)
{
	// Les ordres sont des suggestions. Chance d'obéir :
	//   base + expérience + officier − manque de moral − pertes
	float Chance = Tuning->BaseObedience;
	Chance += S.Experience * Tuning->ExperienceObedience;
	if (S.bOfficerAlive)
	{
		Chance += Tuning->OfficerObedience;
	}
	const float MissingMorale = FMath::Max(0.f, Tuning->ObedienceMoraleRef - S.Morale) / FMath::Max(1.f, Tuning->ObedienceMoraleRef);
	Chance -= MissingMorale * Tuning->MoraleDisobedience;
	Chance -= S.LossRatio() * Tuning->LossesDisobedience;
	Chance = FMath::Clamp(Chance, 0.f, 1.f);

	const bool bObeys = Rng.FRand() < Chance;
	const bool bWasDisobeying = S.bDisobeying;

	// Ce qui ne change pas : la formation choisie par l'officier est réappliquée juste après.
	if (bObeys)
	{
		S.ActiveOrders = S.GivenOrders;
		S.bDisobeying = false;
	}
	else
	{
		// Désobéir = revenir à ses ordres par défaut, et devenir prudente si le moral est bas.
		S.ActiveOrders = S.Troop->DefaultOrders;
		if (S.Morale < Tuning->CautiousMorale)
		{
			S.ActiveOrders.Aggression = EABAggression::AvoidConflict;
		}
		// Les ordres par défaut sont identiques aux tiens : ce n'est pas vraiment désobéir.
		S.bDisobeying = S.ActiveOrders != S.GivenOrders;
	}

	if (S.bDisobeying != bWasDisobeying)
	{
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) %s"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team,
			S.bDisobeying ? TEXT("n'obéit plus à tes ordres") : TEXT("obéit de nouveau"));
	}
}

void UABBattleSubsystem::ApplyOfficerRules(FABSquadState& S)
{
	// Premier jalon : une seule règle d'officier.
	// Le lancier avec officier passe en hérisson quand une cavalerie ennemie approche.
	const FABOrders& Base = S.bDisobeying ? S.Troop->DefaultOrders : S.GivenOrders;

	bool bWantHedgehog = false;
	if (S.bOfficerAlive && S.Troop->AntiCavalry > 0.f)
	{
		for (const FABSquadState& E : Squads)
		{
			if (E.Team != S.Team && E.IsStanding() && IsCavalry(E) && EdgeGap(S, E) < Tuning->OfficerCavalryAlert)
			{
				bWantHedgehog = true;
				break;
			}
		}
	}

	if (bWantHedgehog && !S.bOfficerOverride)
	{
		S.bOfficerOverride = true;
		S.ActiveOrders.Formation = EABFormation::Hedgehog;
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) : l'officier fait former le hérisson"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
	}
	else if (!bWantHedgehog && S.bOfficerOverride)
	{
		S.bOfficerOverride = false;
		S.ActiveOrders.Formation = Base.Formation;
	}
	else if (S.bOfficerOverride)
	{
		S.ActiveOrders.Formation = EABFormation::Hedgehog;	// au cas où l'obéissance vient de le réécrire
	}
}

bool UABBattleSubsystem::IsKnownByTeam(const FABSquadState& Enemy, int32 Team) const
{
	// Premier jalon : pas de brouillard de guerre, tout le monde voit tout (la plaine est dégagée).
	// Avec bUseVisionRange, une escouade ne réagit qu'aux ennemis que son camp voit
	// (portée de vue de chaque troupe) : c'est le début du brouillard du jalon 2.
	if (!Tuning->bUseVisionRange)
	{
		return true;
	}
	for (const FABSquadState& Ally : Squads)
	{
		if (Ally.Team == Team && Ally.IsStanding()
			&& FVector2D::DistSquared(Ally.Position, Enemy.Position) <= FMath::Square(Ally.Troop->VisionRange))
		{
			return true;
		}
	}
	return false;
}

bool UABBattleSubsystem::AcceptsTarget(const FABSquadState& Me, const FABSquadState& E) const
{
	if (E.Team == Me.Team || !E.IsAlive() || !IsKnownByTeam(E, Me.Team))
	{
		return false;
	}

	const FABOrders& O = Me.ActiveOrders;
	const bool bHold = (O.Movement == EABMovement::HoldPosition) || Me.bOfficerOverride;
	const float Dist = FVector2D::Distance(Me.Position, E.Position);

	// Une troupe en fuite n'est poursuivie que de près, et seulement par une troupe qui attaque à vue.
	if (E.Mode == EABSquadMode::Fleeing)
	{
		if (O.Aggression != EABAggression::AttackOnSight || bHold || Dist > Tuning->PursuitRadius)
		{
			return false;
		}
	}

	// Agressivité.
	switch (O.Aggression)
	{
	case EABAggression::AttackOnSight:
		break;
	case EABAggression::AvoidConflict:
		return false;
	case EABAggression::AvoidExceptTargets:
	case EABAggression::AvoidExceptTargetsAvoidY:
		if (!E.Troop->Tags.HasAny(O.AggressionTargets))
		{
			return false;
		}
		break;
	}
	if (O.Aggression == EABAggression::AvoidExceptTargetsAvoidY && E.Troop->Tags.HasAny(O.AvoidTargets))
	{
		return false;
	}

	// « Tenir position » : un tireur tire sur ce qui est à portée, une troupe de mêlée ne s'éloigne pas de son point.
	if (bHold)
	{
		if (IsRanged(Me) && Me.AmmoLeft > 0)
		{
			return Dist <= Me.Troop->Range;
		}
		return FVector2D::Distance(Me.Anchor, E.Position) <= Tuning->HoldEngageRadius;
	}
	return true;
}

float UABBattleSubsystem::ScoreTarget(const FABSquadState& Me, const FABSquadState& E) const
{
	const float Dist = FVector2D::Distance(Me.Position, E.Position);
	float Score = -Dist / 1000.f;	// −1 point par 10 m : plus proche = mieux

	if (Me.ActiveOrders.Aggression != EABAggression::AttackOnSight && E.Troop->Tags.HasAny(Me.ActiveOrders.AggressionTargets))
	{
		Score += Tuning->PreferredTargetBonus;
	}
	if (SideOf(E, Me.Position) != EABSide::Front)
	{
		Score += Tuning->FlankTargetBonus;
	}
	if (IsRanged(Me) && Dist <= Me.Troop->Range)
	{
		Score += Tuning->InRangeTargetBonus;
	}
	if (E.Id == Me.TargetId)
	{
		Score += Tuning->KeepTargetBonus;
	}
	return Score;
}

void UABBattleSubsystem::ChooseTarget(FABSquadState& S)
{
	int32 Best = INDEX_NONE;
	float BestScore = -FLT_MAX;
	for (const FABSquadState& E : Squads)
	{
		if (!AcceptsTarget(S, E))
		{
			continue;
		}
		const float Score = ScoreTarget(S, E);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = E.Id;
		}
	}
	S.TargetId = Best;
}

// =====================================================================
// Déplacements
// =====================================================================

const FABSquadState* UABBattleSubsystem::NearestEnemy(const FABSquadState& S, bool bKnownOnly) const
{
	const FABSquadState* Best = nullptr;
	float BestDist = FLT_MAX;
	for (const FABSquadState& E : Squads)
	{
		if (E.Team == S.Team || !E.IsStanding() || (bKnownOnly && !IsKnownByTeam(E, S.Team)))
		{
			continue;
		}
		const float D = FVector2D::DistSquared(S.Position, E.Position);
		if (D < BestDist)
		{
			BestDist = D;
			Best = &E;
		}
	}
	return Best;
}

float UABBattleSubsystem::AvoidRadius(const FABSquadState& Me, const FABSquadState& E) const
{
	const FABOrders& O = Me.ActiveOrders;
	if (O.Aggression == EABAggression::AttackOnSight || !E.IsStanding())
	{
		return 0.f;
	}

	// Les « Y » : contournés à la distance choisie.
	if (O.Aggression == EABAggression::AvoidExceptTargetsAvoidY && E.Troop->Tags.HasAny(O.AvoidTargets))
	{
		switch (O.AvoidDistance)
		{
		case EABAvoidDistance::OutOfCharge: return Tuning->AvoidChargeDistance;
		case EABAvoidDistance::OutOfRange:  return Tuning->AvoidRangeDistance;
		case EABAvoidDistance::OutOfSight:  return E.Troop->VisionRange;
		}
	}

	// Les autres ennemis qui ne sont pas des cibles : on garde un peu de distance (« évite le conflit »).
	const bool bIsTarget = (O.Aggression != EABAggression::AvoidConflict) && E.Troop->Tags.HasAny(O.AggressionTargets);
	return bIsTarget ? 0.f : Tuning->AvoidConflictDistance;
}

FVector2D UABBattleSubsystem::SteerAround(const FABSquadState& S, const FVector2D& Desired) const
{
	// Contournement : chaque ennemi à éviter repousse, et pousse aussi sur le côté
	// (du côté qui rapproche du but), pour faire le tour au lieu de s'arrêter devant.
	FVector2D Dir = Desired;
	for (const FABSquadState& E : Squads)
	{
		if (E.Team == S.Team)
		{
			continue;
		}
		const float Radius = AvoidRadius(S, E);
		if (Radius <= 0.f)
		{
			continue;
		}
		const float Gap = EdgeGap(S, E);
		if (Gap >= Radius)
		{
			continue;
		}
		const FVector2D Away = (S.Position - E.Position).GetSafeNormal();
		FVector2D Tangent(-Away.Y, Away.X);
		if (FVector2D::DotProduct(Tangent, Desired) < 0.f)
		{
			Tangent = -Tangent;
		}
		const float W = (Radius - FMath::Max(Gap, 0.f)) / Radius * Tuning->AvoidStrength;
		Dir += Away * W + Tangent * W * 0.75f;
	}
	return Dir;
}

void UABBattleSubsystem::Move(FABSquadState& S, float Dt)
{
	const UABTroopData* T = S.Troop;
	const float TurnRate = IsCavalry(S) ? Tuning->CavalryTurnRate : Tuning->InfantryTurnRate;

	FVector2D Goal = S.Position;		// où aller
	bool bMove = false;
	bool bRun = false;
	bool bBackward = false;				// recule en gardant la face à l'ennemi
	float SpeedMult = 1.f;
	TOptional<float> FaceYaw;			// orientation voulue si on ne marche pas

	switch (S.Mode)
	{
	case EABSquadMode::Fleeing:
	{
		Goal = FleePoint(S);
		bMove = true;
		bRun = true;
		if (FVector2D::Distance(S.Position, Goal) < 300.f)
		{
			S.Mode = EABSquadMode::Destroyed;
			S.bLeftField = true;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) a quitté le champ de bataille"), BattleTime, *T->DisplayName.ToString(), S.Team);
			return;
		}
		break;
	}
	case EABSquadMode::GivingGround:
	{
		// Recule lentement à l'opposé de ses adversaires, en leur faisant face.
		FVector2D Away = FVector2D::ZeroVector;
		for (int32 Id : S.Contacts)
		{
			Away += (S.Position - Squads[Id].Position).GetSafeNormal();
		}
		if (Away.IsNearlyZero())
		{
			Away = -TeamForward[S.Team];
		}
		Away.Normalize();
		Goal = S.Position + Away * 1000.f;
		bMove = true;
		bBackward = true;
		SpeedMult = Tuning->GiveGroundSpeed;
		FaceYaw = YawFromDir(-Away);
		break;
	}
	case EABSquadMode::Steady:
	{
		const FABSquadState* Target = GetSquad(S.TargetId);
		if (Target && !Target->IsAlive())
		{
			Target = nullptr;
		}

		if (S.bDisengaging)
		{
			// Cavalerie qui se dégage pour recharger.
			Goal = S.DisengagePoint;
			bMove = true;
			bRun = true;
			if (FVector2D::Distance(S.Position, Goal) < 500.f || S.StateTimer > 15.f)
			{
				S.bDisengaging = false;
			}
		}
		else if (S.bInMelee)
		{
			// Au contact : on reste et on se bat. Si personne n'est devant, on pivote lentement vers l'ennemi.
			bool bEnemyInFront = false;
			for (int32 Id : S.Contacts)
			{
				bEnemyInFront |= (SideOf(S, Squads[Id].Position) == EABSide::Front);
			}
			if (!bEnemyInFront && S.Contacts.Num() > 0 && S.ActiveOrders.Formation != EABFormation::Hedgehog)
			{
				const FVector2D To = Squads[S.Contacts[0]].Position - S.Position;
				S.Facing = FMath::FixedTurn(S.Facing, YawFromDir(To), TurnRate * 0.5f * Dt);
			}
		}
		else if (S.bOfficerOverride)
		{
			// Hérisson : on ne bouge plus, on fait face à la cavalerie la plus proche.
			if (const FABSquadState* Near = NearestEnemy(S, true))
			{
				FaceYaw = YawFromDir(Near->Position - S.Position);
			}
		}
		else if (Target)
		{
			const float Dist = FVector2D::Distance(S.Position, Target->Position);
			if (IsRanged(S) && S.AmmoLeft > 0)
			{
				// Tireur : s'approche juste assez pour être à portée.
				if (Dist > T->Range * 0.9f)
				{
					Goal = Target->Position;
					bMove = true;
				}
				else
				{
					FaceYaw = YawFromDir(Target->Position - S.Position);
				}
			}
			else
			{
				// Mêlée : on marche sur la cible, et on charge sur la fin.
				Goal = Target->Position;
				bMove = true;
				const float Gap = EdgeGap(S, *Target);
				if (Gap < Tuning->ChargeStartDistance)
				{
					bRun = true;
					// Il faut de l'élan : pas de nouvelle charge si on est déjà presque au contact.
					if (!S.bCharging && Gap > Tuning->ChargeMinRunUp)
					{
						S.bCharging = true;
					}
				}
			}
		}
		else
		{
			// Pas de cible acceptable : on applique l'ordre de déplacement.
			const FABSquadState* Leader = GetSquad(S.FollowSquadId);
			const bool bFollow = S.ActiveOrders.Movement == EABMovement::Follow && Leader && Leader->IsStanding();
			if (bFollow)
			{
				Goal = Leader->Position + LocalToWorld(S.FollowOffset, Leader->Facing);
				FaceYaw = Leader->Facing;
			}
			else if (S.ActiveOrders.Movement == EABMovement::AdvanceTo)
			{
				if (!S.bAdvanceTowardEnemy)
				{
					Goal = S.AdvanceTarget;
				}
				else if (S.ActiveOrders.Aggression == EABAggression::AttackOnSight)
				{
					// « Avance vers l'ennemi le plus proche » (connu ou non : la plaine est dégagée).
					const FABSquadState* Near = NearestEnemy(S, false);
					Goal = Near ? Near->Position : TeamHome[1 - S.Team];
				}
				else
				{
					Goal = TeamHome[1 - S.Team];
				}
				// Arrivée : ce point devient la position à tenir.
				S.Anchor = Goal;
			}
			else
			{
				// Tenir position (ou suivre un chef qui n'est plus là).
				if (S.ActiveOrders.Movement == EABMovement::Follow)
				{
					S.Anchor = S.Position;
				}
				Goal = S.Anchor;
			}

			bMove = FVector2D::Distance(S.Position, Goal) > 200.f;
			if (!bMove && !FaceYaw.IsSet())
			{
				if (const FABSquadState* Near = NearestEnemy(S, true))
				{
					FaceYaw = YawFromDir(Near->Position - S.Position);
				}
			}
		}

		if (!Target || S.bInMelee)
		{
			S.bCharging = S.bCharging && S.bInMelee;	// l'impact est traité en mêlée
		}
		break;
	}
	default:
		return;
	}

	// Contournement des ennemis à éviter (même à l'arrêt : on s'écarte s'ils approchent).
	FVector2D ToGoal = Goal - S.Position;
	const float DistToGoal = ToGoal.Size();
	FVector2D Desired = bMove ? ToGoal / FMath::Max(DistToGoal, 1.f) : FVector2D::ZeroVector;
	if (S.Mode == EABSquadMode::Steady && !S.bInMelee)
	{
		const FVector2D Steered = SteerAround(S, Desired);
		if (!Steered.Equals(Desired, 0.01f))
		{
			bMove = Steered.Size() > 0.2f;
			// On s'écarte d'une menace : au pas de course si c'est fort.
			bRun |= (Steered - Desired).Size() > 1.f;
			Desired = Steered.GetSafeNormal();
		}
	}

	// Vitesse.
	float Speed = 0.f;
	if (bMove)
	{
		float FormationMult = 1.f;
		switch (S.ActiveOrders.Formation)
		{
		case EABFormation::Line:     FormationMult = Tuning->LineSpeed; break;
		case EABFormation::Column:   FormationMult = Tuning->ColumnSpeed; break;
		case EABFormation::Hedgehog: FormationMult = Tuning->HedgehogSpeed; break;
		default: break;
		}
		Speed = bRun ? T->RunSpeed : T->WalkSpeed * FormationMult;
		if (S.Mode == EABSquadMode::Fleeing)
		{
			Speed = T->RunSpeed;
		}
		Speed *= SpeedMult;

		if (!bBackward)
		{
			// On tourne vers la direction de marche ; un bloc qui doit pivoter beaucoup ralentit.
			const float WantYaw = YawFromDir(Desired);
			S.Facing = FMath::FixedTurn(S.Facing, WantYaw, TurnRate * Dt);
			const float Misalign = FMath::Abs(FMath::FindDeltaAngleDegrees(S.Facing, WantYaw));
			if (Misalign > 45.f && S.Mode != EABSquadMode::Fleeing)
			{
				Speed *= 0.3f;
			}
		}

		// Ne pas dépasser le but (sauf en s'écartant d'une menace).
		const float Step = FMath::Min(Speed * Dt, FMath::Max(DistToGoal, Speed * Dt * 0.5f));
		S.Position += Desired * Step;
	}

	if (FaceYaw.IsSet() && (!bMove || bBackward))
	{
		S.Facing = FMath::FixedTurn(S.Facing, FaceYaw.GetValue(), TurnRate * Dt);
	}
	S.Facing = FMath::UnwindDegrees(S.Facing);
	S.CurrentSpeed = Speed;
}

void UABBattleSubsystem::SeparateSquads()
{
	// Les blocs ne se traversent pas.
	// Ennemis : on repousse complètement (ils se heurtent et se battent).
	// Alliés : on écarte doucement (ils se gênent mais peuvent se croiser lentement).
	// Une troupe en fuite passe à travers ses alliés.
	for (int32 i = 0; i < Squads.Num(); ++i)
	{
		FABSquadState& A = Squads[i];
		if (!A.IsAlive())
		{
			continue;
		}
		for (int32 j = i + 1; j < Squads.Num(); ++j)
		{
			FABSquadState& B = Squads[j];
			if (!B.IsAlive())
			{
				continue;
			}
			const float Gap = EdgeGap(A, B);
			if (Gap >= 0.f)
			{
				continue;
			}
			const bool bEnemies = A.Team != B.Team;
			if (!bEnemies && (A.Mode == EABSquadMode::Fleeing || B.Mode == EABSquadMode::Fleeing))
			{
				continue;
			}
			FVector2D Push = A.Position - B.Position;
			if (Push.IsNearlyZero())
			{
				Push = FVector2D(1.f, 0.f);
			}
			Push.Normalize();
			const float Amount = bEnemies ? -Gap : -Gap * 0.25f;
			// Celui qui bouge le plus vite est celui qui est repoussé (il a percuté l'autre).
			const float ShareA = (A.CurrentSpeed + 1.f) / (A.CurrentSpeed + B.CurrentSpeed + 2.f);
			A.Position += Push * Amount * ShareA;
			B.Position -= Push * Amount * (1.f - ShareA);
		}
	}
}

void UABBattleSubsystem::UpdateContacts()
{
	for (FABSquadState& S : Squads)
	{
		S.Contacts.Reset();
	}
	for (int32 i = 0; i < Squads.Num(); ++i)
	{
		FABSquadState& A = Squads[i];
		if (!A.IsAlive())
		{
			continue;
		}
		for (int32 j = i + 1; j < Squads.Num(); ++j)
		{
			FABSquadState& B = Squads[j];
			if (!B.IsAlive() || A.Team == B.Team)
			{
				continue;
			}
			if (EdgeGap(A, B) <= Tuning->ContactGap)
			{
				A.Contacts.Add(B.Id);
				B.Contacts.Add(A.Id);
			}
		}
	}
	for (FABSquadState& S : Squads)
	{
		const bool bWasInMelee = S.bInMelee;
		S.bInMelee = S.Contacts.Num() > 0;
		if (S.bInMelee && !bWasInMelee)
		{
			S.MoraleAtContact = S.Morale;
		}
	}
}

// =====================================================================
// Combat
// =====================================================================

void UABBattleSubsystem::Shoot(FABSquadState& S, float Dt)
{
	if (!IsRanged(S) || S.AmmoLeft <= 0 || S.Mode == EABSquadMode::Fleeing)
	{
		return;
	}
	S.ReloadTimer = FMath::Max(0.f, S.ReloadTimer - Dt);
	if (S.ReloadTimer > 0.f || (Tuning->bNoShootingInMelee && S.bInMelee))
	{
		return;
	}

	FABSquadState* Target = GetSquad(S.TargetId);
	if (!Target || !Target->IsAlive())
	{
		return;
	}
	const float Dist = FVector2D::Distance(S.Position, Target->Position);
	if (Dist > S.Troop->Range)
	{
		return;
	}

	// Une volée : chaque tireur touche avec une chance qui baisse avec la distance.
	// Tir en cloche par-dessus les alliés : pas de ligne de tir à dégager, mais peu précis.
	const float HitChance = FMath::Lerp(Tuning->NearHitChance, Tuning->FarHitChance, Dist / FMath::Max(S.Troop->Range, 1.f));
	float Hits = S.Alive * HitChance * Rng.FRandRange(0.7f, 1.3f);

	// Le bouclier arrête une partie des flèches venues de face.
	if (SideOf(*Target, S.Position) == EABSide::Front && Target->Mode != EABSquadMode::Fleeing)
	{
		Hits *= 1.f - Target->Troop->ShieldCover;
	}
	const float Kills = Hits * Tuning->ArrowLethality / (1.f + Target->Troop->Armor / FMath::Max(Tuning->ArrowArmorDivisor, 0.1f));
	Target->PendingLosses += Kills;
	Target->UnderFireTimer = 0.f;

	S.AmmoLeft--;
	S.ReloadTimer = S.Troop->ReloadTime;
	OnVolley.Broadcast(S.Id, Target->Id);

	if (S.AmmoLeft == 0)
	{
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) n'a plus de flèches"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
	}
}

void UABBattleSubsystem::ChargeImpact(FABSquadState& A, FABSquadState& B)
{
	// A arrive au contact de B en courant.
	A.bCharging = false;
	if (A.CurrentSpeed < A.Troop->RunSpeed * Tuning->ChargeMinSpeed || A.Troop->ChargeBonus <= 0.f || B.Mode == EABSquadMode::Fleeing)
	{
		return;
	}

	const EABSide Side = SideOf(B, A.Position);
	const bool bHedgehog = B.ActiveOrders.Formation == EABFormation::Hedgehog;
	const int32 Front = FMath::Min(A.Alive, ABFormation::FilesFor(A.ActiveOrders.Formation, A.Alive, A.Troop->Files));

	// Cavalerie contre des lanciers qui lui font face : la charge est retournée.
	if (IsCavalry(A) && B.Troop->AntiCavalry > 0.f && (Side == EABSide::Front || bHedgehog))
	{
		const int32 Spears = FMath::Min(B.Alive, ABFormation::FilesFor(B.ActiveOrders.Formation, B.Alive, B.Troop->Files));
		const float Mult = bHedgehog ? Tuning->HedgehogAntiCavalry : 1.f;
		A.PendingLosses += Spears * B.Troop->AntiCavalry * Tuning->ChargeImpact * Mult / (1.f + A.Troop->Armor / 10.f);
		LoseMorale(A, Tuning->RepelledChargeMorale);
		LoseMorale(B, bHedgehog ? Tuning->CavalryChargeMoraleHedgehog : Tuning->RepellingSpearMorale);
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] La charge de %s (camp %d) se brise sur les lances de %s"),
			BattleTime, *A.Troop->DisplayName.ToString(), A.Team, *B.Troop->DisplayName.ToString());
		return;
	}

	const float SideMult = bHedgehog ? 1.f : (Side == EABSide::Rear ? Tuning->RearDamage : (Side == EABSide::Flank ? Tuning->FlankDamage : 1.f));
	B.PendingLosses += Front * A.Troop->ChargeBonus * Tuning->ChargeImpact * SideMult / (1.f + B.Troop->Armor / 10.f);

	if (IsCavalry(A))
	{
		LoseMorale(B, bHedgehog ? Tuning->CavalryChargeMoraleHedgehog
			: (Side == EABSide::Front ? Tuning->CavalryChargeMoraleFront : Tuning->CavalryChargeMoraleFlank));
	}
	else
	{
		LoseMorale(B, Tuning->InfantryChargeMorale);
	}
	UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) charge %s %s"), BattleTime, *A.Troop->DisplayName.ToString(), A.Team,
		*B.Troop->DisplayName.ToString(), Side == EABSide::Front ? TEXT("de face") : (Side == EABSide::Flank ? TEXT("de flanc") : TEXT("de dos")));
}

void UABBattleSubsystem::ResolveMelee(float Dt)
{
	// Charges : un bloc qui arrivait en courant percute.
	for (FABSquadState& A : Squads)
	{
		if (A.IsAlive() && A.bCharging && A.bInMelee)
		{
			FABSquadState* B = GetSquad(A.TargetId);
			if (!B || !A.Contacts.Contains(B->Id))
			{
				B = &Squads[A.Contacts[0]];
			}
			ChargeImpact(A, *B);
		}
	}

	// On ne simule pas chaque duel : des pertes par seconde entre deux blocs au contact.
	for (FABSquadState& A : Squads)
	{
		if (!A.IsAlive() || !A.bInMelee || A.Mode == EABSquadMode::Fleeing || A.bDisengaging)
		{
			continue;	// en fuite ou en train de se dégager : on ne frappe plus
		}

		// Seul le premier rang frappe, réparti entre les adversaires.
		const int32 Files = ABFormation::FilesFor(A.ActiveOrders.Formation, A.Alive, A.Troop->Files);
		const float FrontRank = static_cast<float>(FMath::Min(A.Alive, Files)) / A.Contacts.Num();

		for (int32 Id : A.Contacts)
		{
			FABSquadState& B = Squads[Id];

			// A est-il pris de flanc ou de dos par B ? Alors peu de ses hommes peuvent riposter.
			float Strikers = FrontRank;
			if (A.ActiveOrders.Formation != EABFormation::Hedgehog)
			{
				const EABSide MySide = SideOf(A, B.Position);
				Strikers *= (MySide == EABSide::Flank) ? Tuning->StrikersWhenFlanked : (MySide == EABSide::Rear ? Tuning->StrikersWhenRear : 1.f);
			}

			float Attack = A.Troop->MeleeAttack;
			if (A.Troop->AntiCavalry > 0.f && IsCavalry(B))
			{
				const bool bHedgehog = A.ActiveOrders.Formation == EABFormation::Hedgehog;
				if (bHedgehog || SideOf(A, B.Position) == EABSide::Front)
				{
					Attack += A.Troop->AntiCavalry * (bHedgehog ? Tuning->HedgehogAntiCavalry : 1.f);
				}
			}
			const float Defense = B.Troop->MeleeDefense * (B.Mode == EABSquadMode::Fleeing ? Tuning->FleeingDefense : 1.f);
			const float Hit = Attack / FMath::Max(Attack + Defense, 0.1f);
			const float ArmorMult = 1.f / (1.f + B.Troop->Armor / 10.f);

			const EABSide Side = SideOf(B, A.Position);
			float SideMult = 1.f;
			if (Side == EABSide::Flank) { SideMult = Tuning->FlankDamage; }
			if (Side == EABSide::Rear) { SideMult = Tuning->RearDamage; }

			B.PendingLosses += Strikers * Hit * ArmorMult * SideMult * Tuning->MeleeLethality * Dt;
		}

		A.Experience = FMath::Min(1.f, A.Experience + Tuning->ExperienceGainPerSecond * Dt);
	}
}

void UABBattleSubsystem::ApplyLosses(FABSquadState& S, float Dt)
{
	S.RecentLosses *= FMath::Exp(-Dt / FMath::Max(Tuning->LossMemory, 0.1f));
	S.UnderFireTimer += Dt;

	// Les pertes entières sont retirées, la fraction reste en réserve.
	const int32 Lost = FMath::Min(FMath::FloorToInt(S.PendingLosses), S.Alive);
	if (Lost <= 0)
	{
		return;
	}
	S.PendingLosses -= Lost;

	// L'officier peut faire partie des tués.
	for (int32 k = 0; k < Lost && S.bOfficerAlive; ++k)
	{
		const int32 Before = S.Alive - k;
		if (Rng.FRand() < Tuning->OfficerExposure / FMath::Max(Before, 1))
		{
			S.bOfficerAlive = false;
			LoseMorale(S, Tuning->OfficerDeathMorale);
			// Sa troupe repasse en ordres simples.
			if (S.bOfficerOverride)
			{
				S.bOfficerOverride = false;
				S.ActiveOrders.Formation = (S.bDisobeying ? S.Troop->DefaultOrders : S.GivenOrders).Formation;
			}
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] L'officier de %s (camp %d) est tombé"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
		}
	}

	S.Alive -= Lost;
	S.RecentLosses += Lost;
	LoseMorale(S, Tuning->MoralePerPercentLost * 100.f * Lost / FMath::Max(S.StartAlive, 1));

	if (S.Alive <= 0)
	{
		S.Alive = 0;
		S.Mode = EABSquadMode::Destroyed;
		S.bOfficerAlive = false;
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) est anéantie"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
	}
}

// =====================================================================
// Moral
// =====================================================================

void UABBattleSubsystem::LoseMorale(FABSquadState& S, float Amount)
{
	// L'expérience amortit tout : une troupe vétérane perd moins de moral pour la même cause.
	const float Damping = 1.f - S.Experience * Tuning->ExperienceDamping;
	S.Morale = FMath::Clamp(S.Morale - Amount * Damping, 0.f, 100.f);
}

void UABBattleSubsystem::UpdateMorale(FABSquadState& S, float Dt)
{
	if (S.Mode == EABSquadMode::Fleeing)
	{
		return;	// une troupe en fuite ne se reprend pas au premier jalon
	}

	// Attaqué de flanc ou de dos (on garde le pire).
	float Pressure = 0.f;
	if (S.ActiveOrders.Formation != EABFormation::Hedgehog)
	{
		for (int32 Id : S.Contacts)
		{
			const FABSquadState& E = Squads[Id];
			if (E.Mode == EABSquadMode::Fleeing)
			{
				continue;
			}
			const EABSide Side = SideOf(S, E.Position);
			if (Side == EABSide::Rear) { Pressure = FMath::Max(Pressure, Tuning->RearMoralePerSecond); }
			if (Side == EABSide::Flank) { Pressure = FMath::Max(Pressure, Tuning->FlankedMoralePerSecond); }
		}
	}

	// Sous les flèches sans pouvoir répondre.
	const bool bUnderFire = S.UnderFireTimer < Tuning->UnderFireMemory;
	const bool bCanReply = IsRanged(S) && S.AmmoLeft > 0;
	if (bUnderFire && !bCanReply)
	{
		Pressure += Tuning->UnderFireMoralePerSecond;
	}
	if (Pressure > 0.f)
	{
		LoseMorale(S, Pressure * Dt);
	}

	// Danger proche ?
	bool bDanger = S.bInMelee || bUnderFire;
	bool bAllySupport = false;
	for (const FABSquadState& O : Squads)
	{
		if (O.Id == S.Id || !O.IsAlive())
		{
			continue;
		}
		const float Gap = EdgeGap(S, O);
		if (O.Team != S.Team && O.IsStanding() && Gap < Tuning->DangerRadius)
		{
			bDanger = true;
		}
		if (O.Team == S.Team && O.Mode == EABSquadMode::Steady && Gap < Tuning->AllySupportRadius)
		{
			bAllySupport = true;
		}
	}
	S.SafeTimer = bDanger ? 0.f : S.SafeTimer + Dt;

	// Remontées, jamais au-dessus du moral de base.
	float Gain = 0.f;
	if (bAllySupport) { Gain += Tuning->AllySupportPerSecond * Dt; }
	if (S.SafeTimer >= Tuning->SafeDelay) { Gain += Tuning->SafeRecoveryPerSecond * Dt; }
	const float Room = FMath::Max(0.f, S.Troop->BaseMorale - S.Morale);
	S.Morale += FMath::Min(Gain, Room);
}

void UABBattleSubsystem::UpdateMode(FABSquadState& S, float Dt)
{
	S.StateTimer += Dt;
	if (!S.IsStanding())
	{
		return;
	}

	// Moral à zéro : fuite, même pour une troupe qui avait choisi de se sacrifier.
	if (S.Morale <= 0.f)
	{
		StartFleeing(S);
		return;
	}

	// Cavalerie : reste au contact tant que son moral tient, puis se dégage pour recharger.
	if (S.Mode == EABSquadMode::Steady && S.bInMelee && IsCavalry(S) && !S.bDisengaging
		&& S.Morale < S.MoraleAtContact - Tuning->CavalryDisengageMoraleDrop)
	{
		FVector2D Away = FVector2D::ZeroVector;
		for (int32 Id : S.Contacts)
		{
			Away += (S.Position - Squads[Id].Position).GetSafeNormal();
		}
		Away = Away.IsNearlyZero() ? -TeamForward[S.Team] : Away.GetSafeNormal();
		S.bDisengaging = true;
		S.bCharging = false;
		S.DisengagePoint = S.Position + Away * Tuning->CavalryDisengageDistance;
		S.StateTimer = 0.f;
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) se dégage pour recharger"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
	}

	// Perd-elle l'échange ? Moral plus bas que l'adversaire, ou pertes plus rapides.
	bool bLosing = false;
	if (S.bInMelee && !S.bDisengaging)
	{
		float OppMorale = 0.f;
		float OppLossRate = 0.f;
		int32 Opponents = 0;
		for (int32 Id : S.Contacts)
		{
			const FABSquadState& E = Squads[Id];
			if (!E.IsStanding())
			{
				continue;
			}
			OppMorale = FMath::Max(OppMorale, E.Morale);
			OppLossRate += E.RecentLossRate();
			++Opponents;
		}
		if (Opponents > 0)
		{
			OppLossRate /= Opponents;
			bLosing = (S.Morale + Tuning->MoraleMargin < OppMorale)
				|| (S.RecentLossRate() > OppLossRate + Tuning->LossRateMargin);
		}

		// Instinct de l'archer au contact : il se bat si son moral est haut, recule s'il est bas.
		if (IsRanged(S) && S.Morale < Tuning->RangedStandMorale)
		{
			bLosing = true;
		}
	}

	if (bLosing)
	{
		S.NotLosingTimer = 0.f;
		if (S.bHoldsToDeath)
		{
			return;	// tient jusqu'au bout (jusqu'à l'anéantissement ou un moral à zéro)
		}
		if (S.Morale < Tuning->FleeMorale)
		{
			StartFleeing(S);
			return;
		}
		if (S.Mode == EABSquadMode::Steady)
		{
			// Seule une troupe au moral élevé ou très expérimentée peut choisir de se sacrifier.
			if (!S.bSacrificeRolled)
			{
				S.bSacrificeRolled = true;
				const bool bCanSacrifice = S.Troop->BaseMorale >= Tuning->SacrificeMinBaseMorale || S.Experience >= Tuning->SacrificeMinExperience;
				if (bCanSacrifice && Rng.FRand() < Tuning->SacrificeChance)
				{
					S.bHoldsToDeath = true;
					UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) refuse de céder : elle tiendra jusqu'au bout"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
					return;
				}
			}
			S.Mode = EABSquadMode::GivingGround;
			S.StateTimer = 0.f;
			S.bCharging = false;
			UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) cède du terrain"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
		}
		return;
	}

	// Hors de l'échange perdu.
	S.NotLosingTimer += Dt;
	if (!S.bInMelee && S.Morale < Tuning->PanicMorale)
	{
		StartFleeing(S);
		return;
	}
	if (S.Mode == EABSquadMode::GivingGround && S.NotLosingTimer >= Tuning->RecoverDelay)
	{
		S.Mode = EABSquadMode::Steady;
		S.StateTimer = 0.f;
		S.Anchor = S.Position;	// elle tient là où elle s'est arrêtée
		UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) se ressaisit"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);
	}
}

void UABBattleSubsystem::StartFleeing(FABSquadState& S)
{
	S.Mode = EABSquadMode::Fleeing;
	S.StateTimer = 0.f;
	S.bCharging = false;
	S.bDisengaging = false;
	S.TargetId = INDEX_NONE;
	UE_LOG(LogAutoBattler, Log, TEXT("[%.1f s] %s (camp %d) s'enfuit !"), BattleTime, *S.Troop->DisplayName.ToString(), S.Team);

	// La peur se propage aux voisins.
	for (FABSquadState& Ally : Squads)
	{
		if (Ally.Id != S.Id && Ally.Team == S.Team && Ally.IsStanding() && EdgeGap(S, Ally) < Tuning->AllyFleeRadius)
		{
			LoseMorale(Ally, Tuning->AllyFleeMorale);
		}
	}
}

void UABBattleSubsystem::CheckEnd()
{
	// Déroute ou anéantissement : un camp n'a plus aucune escouade ferme ou en recul ordonné.
	bool bStanding[2] = { false, false };
	for (const FABSquadState& S : Squads)
	{
		if (S.IsStanding())
		{
			bStanding[S.Team] = true;
		}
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

// =====================================================================
// Géométrie
// =====================================================================

FVector2D UABBattleSubsystem::HalfExtentOf(const FABSquadState& S) const
{
	const FVector2D Half = ABFormation::HalfExtent(S.ActiveOrders.Formation, FMath::Max(S.Alive, 1), S.Troop->Files, S.Troop->Spacing);
	return FVector2D(FMath::Max(Half.X, 50.f), FMath::Max(Half.Y, 50.f));
}

float UABBattleSubsystem::SupportRadius(const FABSquadState& S, const FVector2D& Dir) const
{
	// Distance du centre au bord du rectangle de l'escouade, dans la direction Dir (monde, unitaire).
	const FVector2D Half = HalfExtentOf(S);
	const FVector2D L = WorldToLocal(Dir, S.Facing);
	const float Inv = FMath::Max(FMath::Abs(L.X) / Half.X, FMath::Abs(L.Y) / Half.Y);
	return Inv > KINDA_SMALL_NUMBER ? 1.f / Inv : FMath::Max(Half.X, Half.Y);
}

float UABBattleSubsystem::EdgeGap(const FABSquadState& A, const FABSquadState& B) const
{
	// Écart entre les bords des deux blocs, le long de la ligne qui joint leurs centres.
	const FVector2D Delta = B.Position - A.Position;
	const float Dist = Delta.Size();
	if (Dist < KINDA_SMALL_NUMBER)
	{
		return -FMath::Max(HalfExtentOf(A).GetMax(), HalfExtentOf(B).GetMax());
	}
	const FVector2D Dir = Delta / Dist;
	return Dist - SupportRadius(A, Dir) - SupportRadius(B, -Dir);
}

EABSide UABBattleSubsystem::SideOf(const FABSquadState& Defender, const FVector2D& From) const
{
	if (Defender.Mode == EABSquadMode::Fleeing)
	{
		return EABSide::Rear;		// une troupe en fuite tourne le dos
	}
	if (Defender.ActiveOrders.Formation == EABFormation::Hedgehog)
	{
		return EABSide::Front;		// le hérisson n'a pas de flanc
	}
	const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(Defender.Facing, YawFromDir(From - Defender.Position)));
	if (Angle <= 60.f) { return EABSide::Front; }
	if (Angle <= 120.f) { return EABSide::Flank; }
	return EABSide::Rear;
}

FVector2D UABBattleSubsystem::FleePoint(const FABSquadState& S) const
{
	// Vers l'arrière de son camp, hors du terrain.
	return TeamHome[S.Team] - TeamForward[S.Team] * Tuning->FleeExitDistance;
}

bool UABBattleSubsystem::IsCavalry(const FABSquadState& S) const
{
	return S.Troop && S.Troop->Tags.HasTag(CavalryTag());
}

bool UABBattleSubsystem::IsRanged(const FABSquadState& S) const
{
	return S.Troop && S.Troop->Range > 0.f;
}
