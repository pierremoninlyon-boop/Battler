#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ABBattleGameMode.generated.h"

// Règles de la partie : quelle caméra, quel contrôleur, et la mise en place de la bataille.
UCLASS()
class AUTOBATTLER_API AABBattleGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AABBattleGameMode();

protected:
	virtual void BeginPlay() override;
};
