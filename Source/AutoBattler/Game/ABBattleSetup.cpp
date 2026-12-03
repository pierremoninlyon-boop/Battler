#include "Game/ABBattleSetup.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABDefaultContent.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"

AABBattleSetup::AABBattleSetup()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

AABBattleSetup* AABBattleSetup::Find(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AABBattleSetup> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AABBattleSetup::BeginPlay()
{
	Super::BeginPlay();

	DemoPlayerArmy = ABDefaultContent::MakeDemoArmy(this);
	DemoEnemyArmy = ABDefaultContent::MakeDemoArmy(this);

	EnsureZones();
	Redeploy(false);
}

void AABBattleSetup::EnsureZones()
{
	// Zones déjà posées dans la map ?
	for (TActorIterator<AABDeploymentZone> It(GetWorld()); It; ++It)
	{
		if (!PlayerZone && It->Team == 0) { PlayerZone = *It; }
		if (!EnemyZone && It->Team == 1) { EnemyZone = *It; }
	}

	// Sinon on les crée face à face, autour de ce Setup. Le +X de chaque zone pointe vers l'ennemi.
	const FVector Center = GetActorLocation();
	const float Half = AutoZoneDistance * 0.5f;
	if (!PlayerZone)
	{
		PlayerZone = GetWorld()->SpawnActor<AABDeploymentZone>(Center - FVector(Half, 0.f, 0.f), FRotator::ZeroRotator);
		PlayerZone->Team = 0;
		PlayerZone->UpdateTeamColor();
	}
	if (!EnemyZone)
	{
		EnemyZone = GetWorld()->SpawnActor<AABDeploymentZone>(Center + FVector(Half, 0.f, 0.f), FRotator(0.f, 180.f, 0.f));
		EnemyZone->Team = 1;
		EnemyZone->UpdateTeamColor();
	}
}

void AABBattleSetup::Redeploy(bool bNewSeed)
{
	if (bNewSeed)
	{
		Seed = FMath::Rand();
	}

	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	Battle->ClearBattle();
	Battle->DeployArmy(PlayerArmy ? PlayerArmy.Get() : DemoPlayerArmy.Get(), 0, PlayerZone);
	Battle->DeployArmy(EnemyArmy ? EnemyArmy.Get() : DemoEnemyArmy.Get(), 1, EnemyZone);
	UE_LOG(LogAutoBattler, Log, TEXT("Armées déployées. Espace = lancer la bataille, R = redéployer, N = nouvelle graine."));
}

void AABBattleSetup::StartBattle()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->StartBattle(Seed);
	}
}
