#include "Game/ABBattleGameMode.h"
#include "Game/ABBattleSetup.h"
#include "Game/ABCameraPawn.h"
#include "Game/ABCommanderController.h"
#include "Engine/World.h"

AABBattleGameMode::AABBattleGameMode()
{
	DefaultPawnClass = AABCameraPawn::StaticClass();
	PlayerControllerClass = AABCommanderController::StaticClass();
}

void AABBattleGameMode::BeginPlay()
{
	Super::BeginPlay();

	// Pas de Setup posé dans la map : on en crée un au centre, avec l'armée de démonstration.
	if (!AABBattleSetup::Find(this))
	{
		GetWorld()->SpawnActor<AABBattleSetup>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
}
