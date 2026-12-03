#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/ABSquadState.h"
#include "ABBattleSubsystem.generated.h"

class UABArmyPreset;
class UABBehaviorTuning;
class AABDeploymentZone;
class AABSquadActor;

DECLARE_MULTICAST_DELEGATE(FABOnBattleReset);
// Une escouade de tir lance une volée (pour les flèches à l'écran).
DECLARE_MULTICAST_DELEGATE_TwoParams(FABOnVolley, int32 /*ShooterId*/, int32 /*TargetId*/);
// Fin de bataille. Vainqueur = 0 ou 1, ou INDEX_NONE si les deux camps sont défaits en même temps.
DECLARE_MULTICAST_DELEGATE_OneParam(FABOnBattleEnded, int32 /*WinnerTeam*/);

// La simulation de bataille. Un seul par monde, créé automatiquement
// (équivalent Unity : un manager singleton, sans avoir à le poser dans la scène).
//
// Elle ne connaît que des FABSquadState et ne touche jamais aux acteurs visuels :
// ceux-ci lisent l'état et écoutent les événements (OnVolley...).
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

	// Réglages du combat. Nul = valeurs par défaut de UABBehaviorTuning.
	void SetTuning(const UABBehaviorTuning* InTuning);

	// Démarre la simulation.
	void StartBattle(int32 Seed);

	// --- Lecture ---
	const TArray<FABSquadState>& GetSquads() const { return Squads; }
	const FABSquadState* FindSquad(int32 Id) const;
	bool IsBattleRunning() const { return bRunning; }
	bool IsBattleOver() const { return bOver; }
	int32 GetWinner() const { return Winner; }
	float GetBattleTime() const { return BattleTime; }

	FABOnBattleReset OnBattleReset;
	FABOnVolley OnVolley;
	FABOnBattleEnded OnBattleEnded;

	// --- UTickableWorldSubsystem ---
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Pas fixe de la simulation, en secondes.
	static constexpr float StepSeconds = 0.1f;

private:
	// Un pas de simulation, dans l'ordre du guide :
	// décisions → déplacements → tirs → mêlées → pertes → moral → fin.
	void SimulateStep(float Dt);

	// Décisions (toutes les DecisionInterval secondes)
	void Decide(FABSquadState& S);
	void UpdateObedience(FABSquadState& S);
	void ApplyOfficerRules(FABSquadState& S);
	void ChooseTarget(FABSquadState& S);
	bool AcceptsTarget(const FABSquadState& Me, const FABSquadState& Enemy) const;
	float ScoreTarget(const FABSquadState& Me, const FABSquadState& Enemy) const;

	// Déplacements
	void Move(FABSquadState& S, float Dt);
	FVector2D SteerAround(const FABSquadState& S, const FVector2D& Desired) const;
	float AvoidRadius(const FABSquadState& Me, const FABSquadState& Enemy) const;
	void SeparateSquads();
	void UpdateContacts();

	// Combat
	void Shoot(FABSquadState& S, float Dt);
	void ResolveMelee(float Dt);
	void ChargeImpact(FABSquadState& Attacker, FABSquadState& Defender);
	void ApplyLosses(FABSquadState& S, float Dt);

	// Moral
	void UpdateMorale(FABSquadState& S, float Dt);
	void UpdateMode(FABSquadState& S, float Dt);
	void LoseMorale(FABSquadState& S, float Amount);
	void StartFleeing(FABSquadState& S);
	void CheckEnd();

	// Géométrie
	FVector2D HalfExtentOf(const FABSquadState& S) const;
	float SupportRadius(const FABSquadState& S, const FVector2D& Dir) const;
	float EdgeGap(const FABSquadState& A, const FABSquadState& B) const;
	EABSide SideOf(const FABSquadState& Defender, const FVector2D& From) const;
	FVector2D FleePoint(const FABSquadState& S) const;
	const FABSquadState* NearestEnemy(const FABSquadState& S, bool bKnownOnly) const;

	bool IsCavalry(const FABSquadState& S) const;
	bool IsRanged(const FABSquadState& S) const;
	bool IsKnownByTeam(const FABSquadState& Enemy, int32 Team) const;
	FABSquadState* GetSquad(int32 Id);
	const FABSquadState* GetSquad(int32 Id) const;

	UPROPERTY() TArray<FABSquadState> Squads;
	UPROPERTY() TArray<TObjectPtr<AABSquadActor>> Visuals;
	UPROPERTY() TObjectPtr<const UABBehaviorTuning> Tuning;
	UPROPERTY() TObjectPtr<UABBehaviorTuning> DefaultTuning;

	// Pour chaque camp : centre de sa zone et direction « vers l'ennemi ».
	FVector2D TeamHome[2] = { FVector2D(-10000.f, 0.f), FVector2D(10000.f, 0.f) };
	FVector2D TeamForward[2] = { FVector2D(1.f, 0.f), FVector2D(-1.f, 0.f) };

	FRandomStream Rng;
	float Accumulator = 0.f;
	float BattleTime = 0.f;
	int32 NextId = 0;
	int32 Winner = INDEX_NONE;
	bool bRunning = false;
	bool bOver = false;
};
