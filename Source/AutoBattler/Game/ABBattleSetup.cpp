#include "Game/ABBattleSetup.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABDefaultContent.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Data/ABTroopData.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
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

	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->OnBattleEnded.AddUObject(this, &AABBattleSetup::OnBattleEnded);
	}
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

	if (GEngine)
	{
		GEngine->ClearOnScreenDebugMessages();
		GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::White,
			FString::Printf(TEXT("Graine %d. Espace = lancer la bataille, R = rejouer, N = nouvelle graine, T = vitesse"), Seed));
	}
}

void AABBattleSetup::StartBattle()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->SetTuning(Tuning);
		Battle->StartBattle(Seed);
	}
}

void AABBattleSetup::OnBattleEnded(int32 WinnerTeam)
{
	const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	if (!Battle)
	{
		return;
	}

	// Bilan par camp : soldats perdus, escouades en fuite, escouades détruites.
	int32 Lost[2] = { 0, 0 };
	int32 Start[2] = { 0, 0 };
	int32 Fled[2] = { 0, 0 };
	int32 Destroyed[2] = { 0, 0 };
	for (const FABSquadState& S : Battle->GetSquads())
	{
		Start[S.Team] += S.StartAlive;
		Lost[S.Team] += S.StartAlive - S.Alive;
		if (S.Mode == EABSquadMode::Fleeing || S.bLeftField) { ++Fled[S.Team]; }
		else if (S.Mode == EABSquadMode::Destroyed) { ++Destroyed[S.Team]; }
	}

	const FString Title = WinnerTeam == 0 ? TEXT("VICTOIRE DES BLEUS")
		: (WinnerTeam == 1 ? TEXT("VICTOIRE DES ROUGES") : TEXT("Les deux armées sont défaites"));
	const FString Summary = FString::Printf(
		TEXT("%s en %.0f s\nBleus : %d/%d soldats perdus, %d escouades en fuite, %d anéanties\nRouges : %d/%d soldats perdus, %d escouades en fuite, %d anéanties\nR = rejouer la même bataille, N = nouvelle graine"),
		*Title, Battle->GetBattleTime(),
		Lost[0], Start[0], Fled[0], Destroyed[0],
		Lost[1], Start[1], Fled[1], Destroyed[1]);

	UE_LOG(LogAutoBattler, Log, TEXT("%s"), *Summary);
	if (GEngine)
	{
		const FColor Color = WinnerTeam == 0 ? FColor(120, 160, 255) : (WinnerTeam == 1 ? FColor(255, 120, 120) : FColor::White);
		GEngine->AddOnScreenDebugMessage(-1, 60.f, Color, Summary, true, FVector2D(1.5f, 1.5f));
	}
}
