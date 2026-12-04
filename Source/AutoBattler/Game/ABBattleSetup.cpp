#include "Game/ABBattleSetup.h"
#include "AutoBattler.h"
#include "Data/ABArmyPreset.h"
#include "Data/ABDefaultContent.h"
#include "Game/ABDeploymentZone.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Simulation/ABTerrain.h"
#include "Data/ABTerrainSettings.h"
#include "Data/ABTroopData.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// Commande console : « ab.Charge 20 » = chaque armée copiée 20 fois.
	FAutoConsoleCommandWithWorldAndArgs StressCommand(
		TEXT("ab.Charge"),
		TEXT("Test de charge : chaque armée est copiée N fois côte à côte, puis redéployée. Exemple : ab.Charge 20"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AABBattleSetup* Setup = AABBattleSetup::Find(World);
			if (Setup && Args.Num() > 0)
			{
				Setup->SetStressCopies(FCString::Atoi(*Args[0]));
			}
		}));
}

namespace
{
	// Commande console : « ab.Terrain 0 » = sol plat comme avant, « ab.Terrain 1 » = terrain généré.
	FAutoConsoleCommandWithWorldAndArgs TerrainCommand(
		TEXT("ab.Terrain"),
		TEXT("Terrain généré (1) ou sol plat (0), puis redéploie. Exemple : ab.Terrain 0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AABBattleSetup* Setup = AABBattleSetup::Find(World);
			if (Setup && Args.Num() > 0)
			{
				Setup->SetUseTerrain(FCString::Atoi(*Args[0]) != 0);
			}
		}));
}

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

	// Le terrain d'abord : même graine = même carte.
	if (UABTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UABTerrainSubsystem>())
	{
		if (bUseTerrain)
		{
			TArray<const AABDeploymentZone*> Zones;
			Zones.Add(PlayerZone);
			Zones.Add(EnemyZone);
			Terrain->Generate(Seed, TerrainSettings, Zones, PlayerZone ? PlayerZone->GetActorLocation().Z : 0.f);
		}
		else
		{
			Terrain->Clear();
		}
	}

	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	Battle->ClearBattle();
	Battle->DeployArmy(ArmyToDeploy(PlayerArmy ? PlayerArmy.Get() : DemoPlayerArmy.Get(), StressPlayerArmy), 0, PlayerZone);
	Battle->DeployArmy(ArmyToDeploy(EnemyArmy ? EnemyArmy.Get() : DemoEnemyArmy.Get(), StressEnemyArmy), 1, EnemyZone);
	UE_LOG(LogAutoBattler, Log, TEXT("Armées déployées. Espace = lancer la bataille, R = redéployer, N = nouvelle graine."));

	if (GEngine)
	{
		GEngine->ClearOnScreenDebugMessages();
		GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::White,
			FString::Printf(TEXT("Graine %d. Espace = lancer la bataille, R = rejouer, N = nouvelle graine, T = vitesse, V = cônes de vision, B = test de charge"), Seed));
	}
}

const UABArmyPreset* AABBattleSetup::ArmyToDeploy(const UABArmyPreset* Source, TObjectPtr<UABArmyPreset>& Cache)
{
	if (!Source || StressCopies <= 1)
	{
		return Source;
	}
	// Les copies sont posées côte à côte sur le côté (Y), centrées sur l'armée d'origine.
	// Chaque copie est une bataille identique à côté des autres : le comportement n'est pas touché.
	Cache = NewObject<UABArmyPreset>(this);
	Cache->DisplayName = Source->DisplayName;
	for (int32 c = 0; c < StressCopies; ++c)
	{
		const float OffsetY = (c - (StressCopies - 1) * 0.5f) * StressCopySpacing;
		for (FABSquadSpawn Spawn : Source->Squads)
		{
			Spawn.Position.Y += OffsetY;
			Cache->Squads.Add(Spawn);
		}
	}
	return Cache;
}

void AABBattleSetup::SetStressCopies(int32 Copies)
{
	StressCopies = FMath::Clamp(Copies, 1, 500);
	Redeploy(false);
	if (GEngine)
	{
		const UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, FString::Printf(
			TEXT("Test de charge : armées copiées %d fois, %d soldats. Espace = lancer."), StressCopies, Battle ? Battle->GetSoldiers().Num() : 0));
	}
}

void AABBattleSetup::SetUseTerrain(bool bUse)
{
	bUseTerrain = bUse;
	Redeploy(false);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, bUse ? TEXT("Terrain activé") : TEXT("Terrain coupé : sol plat"));
	}
}

void AABBattleSetup::CycleStressCopies()
{
	static const int32 Steps[] = { 1, 2, 5, 10, 20, 40 };
	int32 Next = Steps[0];
	for (int32 Step : Steps)
	{
		if (Step > StressCopies)
		{
			Next = Step;
			break;
		}
	}
	SetStressCopies(Next);
}

void AABBattleSetup::StartBattle()
{
	UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>();
	// Un 2e appui sur Espace pendant la bataille ne doit rien changer (il effaçait les réglages et faisait planter).
	if (Battle && !Battle->IsBattleRunning())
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

	// Bilan par camp : morts, hors de combat (à terre), fuyards (en fuite ou sortis du terrain).
	int32 Start[2] = { 0, 0 };
	int32 DeadCount[2] = { 0, 0 };
	int32 DownCount[2] = { 0, 0 };
	int32 Fled[2] = { 0, 0 };
	for (const FABSoldier& S : Battle->GetSoldiers())
	{
		++Start[S.Team];
		if (S.Act == EABSoldierAct::Dead) { ++DeadCount[S.Team]; }
		else if (S.Act == EABSoldierAct::Down) { ++DownCount[S.Team]; }
		else if (S.Act == EABSoldierAct::Flee || S.Act == EABSoldierAct::Gone) { ++Fled[S.Team]; }
	}

	const FString Title = WinnerTeam == 0 ? TEXT("VICTOIRE DES BLEUS")
		: (WinnerTeam == 1 ? TEXT("VICTOIRE DES ROUGES") : TEXT("Les deux armées sont défaites"));
	const FString Summary = FString::Printf(
		TEXT("%s en %.0f s\nBleus : %d morts, %d hors de combat, %d en fuite sur %d\nRouges : %d morts, %d hors de combat, %d en fuite sur %d\nEmpreinte de la bataille : %08X (graine %d)\nR = rejouer la même bataille, N = nouvelle graine"),
		*Title, Battle->GetBattleTime(),
		DeadCount[0], DownCount[0], Fled[0], Start[0],
		DeadCount[1], DownCount[1], Fled[1], Start[1],
		Battle->ComputeFingerprint(), Seed);

	UE_LOG(LogAutoBattler, Log, TEXT("%s"), *Summary);
	if (GEngine)
	{
		const FColor Color = WinnerTeam == 0 ? FColor(120, 160, 255) : (WinnerTeam == 1 ? FColor(255, 120, 120) : FColor::White);
		GEngine->AddOnScreenDebugMessage(-1, 60.f, Color, Summary, true, FVector2D(1.5f, 1.5f));
	}
}
