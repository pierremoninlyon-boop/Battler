#include "Simulation/ABBattleSubsystem.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABTroopData.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABFormation.h"
#include "Visual/ABSquadActor.h"
#include "Engine/World.h"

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
	Accumulator = 0.f;
	OnBattleReset.Broadcast();
}

int32 UABBattleSubsystem::DeployArmy(const UABArmyPreset* Army, int32 Team, const AABDeploymentZone* Zone)
{
	if (!Army || !Zone)
	{
		UE_LOG(LogAutoBattler, Warning, TEXT("DeployArmy : armée ou zone manquante (équipe %d)"), Team);
		return 0;
	}

	const FTransform ZoneTransform = Zone->GetActorTransform();
	const float ZoneYaw = Zone->GetActorRotation().Yaw;
	int32 Count = 0;

	for (const FABSquadSpawn& Spawn : Army->Squads)
	{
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
		S.Morale = Spawn.Troop->BaseMorale;
		S.Experience = Spawn.Troop->BaseExperience;
		S.AmmoLeft = Spawn.Troop->Ammo;
		S.Mode = EABSquadMode::Deployed;

		// Position relative à la zone -> position monde (2D).
		const FVector World = ZoneTransform.TransformPosition(FVector(Spawn.Position.X, Spawn.Position.Y, 0.f));
		S.Position = FVector2D(World.X, World.Y);
		S.Facing = ZoneYaw + Spawn.Facing;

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

	UE_LOG(LogAutoBattler, Log, TEXT("Équipe %d : %d escouades déployées"), Team, Count);
	return Count;
}

void UABBattleSubsystem::StartBattle(int32 Seed)
{
	Rng.Initialize(Seed);
	Accumulator = 0.f;
	for (FABSquadState& S : Squads)
	{
		if (S.Mode == EABSquadMode::Deployed)
		{
			S.Mode = EABSquadMode::Steady;
		}
	}
	bRunning = true;
	UE_LOG(LogAutoBattler, Log, TEXT("Bataille lancée, graine %d"), Seed);
}

const FABSquadState* UABBattleSubsystem::FindSquad(int32 Id) const
{
	return Squads.FindByPredicate([Id](const FABSquadState& S) { return S.Id == Id; });
}

void UABBattleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bRunning)
	{
		return;
	}

	// Pas fixe : le résultat ne dépend pas du nombre d'images par seconde.
	Accumulator += DeltaTime;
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

void UABBattleSubsystem::SimulateStep(float Dt)
{
	// Étapes 3 et 4 du guide, à écrire ensuite :
	// 1. décisions (toutes les 5 pas) : moral, agressivité, déplacement, formation
	// 2. déplacements
	// 3. tirs
	// 4. mêlées
	// 5. moral : céder du terrain, recul ordonné ou fuite
	// 6. fin de bataille
}
