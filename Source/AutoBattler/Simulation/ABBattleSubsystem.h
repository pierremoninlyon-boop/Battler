#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/ABSquadState.h"
#include "ABBattleSubsystem.generated.h"

class UABArmyPreset;
class AABDeploymentZone;
class AABSquadActor;

DECLARE_MULTICAST_DELEGATE(FABOnBattleReset);

// La simulation de bataille. Un seul par monde, créé automatiquement
// (équivalent Unity : un manager singleton, sans avoir à le poser dans la scène).
UCLASS()
class AUTOBATTLER_API UABBattleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// --- Mise en place ---

	// Efface toutes les escouades et leurs visuels.
	void ClearBattle();

	// Pose une armée dans sa zone de déploiement. Renvoie le nombre d'escouades posées.
	int32 DeployArmy(const UABArmyPreset* Army, int32 Team, const AABDeploymentZone* Zone);

	// Démarre la simulation (étapes 3 et 4 du guide).
	void StartBattle(int32 Seed);

	// --- Lecture ---
	const TArray<FABSquadState>& GetSquads() const { return Squads; }
	const FABSquadState* FindSquad(int32 Id) const;
	bool IsBattleRunning() const { return bRunning; }

	FABOnBattleReset OnBattleReset;

	// --- UTickableWorldSubsystem ---
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Pas fixe de la simulation, en secondes.
	static constexpr float StepSeconds = 0.1f;

private:
	void SimulateStep(float Dt);

	UPROPERTY() TArray<FABSquadState> Squads;
	UPROPERTY() TArray<TObjectPtr<AABSquadActor>> Visuals;

	FRandomStream Rng;
	float Accumulator = 0.f;
	int32 NextId = 0;
	bool bRunning = false;
};
