#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/ABSquadState.h"
#include "Simulation/ABSoldierState.h"
#include "ABBattleSubsystem.generated.h"

class UABArmyPreset;
class UABBehaviorTuning;
class AABDeploymentZone;
class AABSquadActor;

DECLARE_MULTICAST_DELEGATE(FABOnBattleReset);
// Un archer tire une flèche (pour l'affichage). Touché ou non.
DECLARE_MULTICAST_DELEGATE_ThreeParams(FABOnArrow, int32 /*ShooterId*/, int32 /*TargetId*/, bool /*bHit*/);
// Fin de bataille. Vainqueur = 0 ou 1, ou INDEX_NONE si les deux camps sont défaits en même temps.
DECLARE_MULTICAST_DELEGATE_OneParam(FABOnBattleEnded, int32 /*WinnerTeam*/);

// La simulation de bataille, au niveau du soldat. Un seul par monde, créé automatiquement
// (équivalent Unity : un manager singleton, sans avoir à le poser dans la scène).
//
// Chaque soldat perçoit (vision qui se resserre avec la tension), décide selon son rôle
// (son arme + sa place dans la troupe), se déplace, combat. L'officier voit plus large
// et crie des ordres à ceux qui peuvent encore l'entendre.
// La simulation ne touche jamais aux acteurs visuels : ils lisent l'état et écoutent les événements.
UCLASS()
class AUTOBATTLER_API UABBattleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// --- Mise en place ---
	void ClearBattle();
	int32 DeployArmy(const UABArmyPreset* Army, int32 Team, const AABDeploymentZone* Zone);
	void SetTuning(const UABBehaviorTuning* InTuning);
	void StartBattle(int32 Seed);

	// --- Lecture ---
	const TArray<FABSquadState>& GetSquads() const { return Squads; }
	const TArray<FABSoldier>& GetSoldiers() const { return Soldiers; }
	const FABSquadState* FindSquad(int32 Id) const { return Squads.IsValidIndex(Id) ? &Squads[Id] : nullptr; }
	const FABSoldier* FindSoldier(int32 Id) const { return Soldiers.IsValidIndex(Id) ? &Soldiers[Id] : nullptr; }
	const UABBehaviorTuning* GetTuning() const { return Tuning; }
	bool IsBattleRunning() const { return bRunning; }
	bool IsBattleOver() const { return bOver; }
	int32 GetWinner() const { return Winner; }
	float GetBattleTime() const { return BattleTime; }
	// Avancement entre deux pas de simulation (0 à 1), pour lisser l'affichage.
	float GetStepAlpha() const { return Accumulator / StepSeconds; }

	// Ce que le soldat voit : portée et demi-angles de son cône, selon sa tension.
	void GetVision(const FABSoldier& S, float& OutRange, float& OutFocusHalfAngle, float& OutPeripheryHalfAngle) const;
	// bWithSense : compter aussi ce qui est senti tout près, même dans le dos.
	bool CanSee(const FABSoldier& S, const FVector2D& Point, bool bWithSense = true) const;

	// Débogage : 0 = rien, 1 = cônes de vision des officiers, 2 = de tous les soldats.
	int32 DebugVisionLevel = 0;

	FABOnBattleReset OnBattleReset;
	FABOnArrow OnArrow;
	FABOnBattleEnded OnBattleEnded;

	// --- UTickableWorldSubsystem ---
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	static constexpr float StepSeconds = 0.1f;

private:
	void SimulateStep(float Dt);

	// Perception et décisions
	void Perceive(FABSoldier& S);
	void Decide(FABSoldier& S);
	void DecideMelee(FABSoldier& S, const FABSquadState& Squad);
	void DecideArcher(FABSoldier& S, const FABSquadState& Squad);
	void OfficerShouts(FABSquadState& Squad);
	bool Hears(const FABSoldier& S, const FABSquadState& Squad) const;

	// Tension et moral
	void UpdateStress(FABSoldier& S, float Dt);
	void UpdateMorale(FABSoldier& S, float Dt);
	void LoseMorale(FABSoldier& S, float Amount);
	void StartFleeing(FABSoldier& S);
	void Witness(const FABSoldier& Subject, float AllyMorale, float EnemyMorale);

	// Déplacement et combat
	void Move(FABSoldier& S, float Dt);
	void Melee(FABSoldier& S, float Dt);
	void Shoot(FABSoldier& S, float Dt);
	void Strike(FABSoldier& Attacker, FABSoldier& Defender);
	void Wound(FABSoldier& Victim, bool bUnseen);

	// Outils
	void UpdateSquads();
	void CheckEnd();
	bool IsRanged(const FABSoldier& S) const;
	// Aucun camarade sur la ligne de tir (tir tendu possible).
	bool IsLineOfFireClear(const FABSoldier& Shooter, const FABSoldier& Target) const;
	const UABTroopData* TroopOf(const FABSoldier& S) const;
	FVector2D FleePoint(const FABSoldier& S) const;
	float BaseMorale(const FABSoldier& S) const;

	UPROPERTY() TArray<FABSquadState> Squads;
	UPROPERTY() TArray<FABSoldier> Soldiers;
	UPROPERTY() TArray<TObjectPtr<AABSquadActor>> Visuals;
	UPROPERTY() TObjectPtr<const UABBehaviorTuning> Tuning;
	UPROPERTY() TObjectPtr<UABBehaviorTuning> DefaultTuning;

	// Pour chaque camp : centre de sa zone et direction « vers l'ennemi ».
	FVector2D TeamHome[2] = { FVector2D(-10000.f, 0.f), FVector2D(10000.f, 0.f) };
	FVector2D TeamForward[2] = { FVector2D(1.f, 0.f), FVector2D(-1.f, 0.f) };

	FRandomStream Rng;
	float Accumulator = 0.f;
	float BattleTime = 0.f;
	int32 Winner = INDEX_NONE;
	bool bRunning = false;
	bool bOver = false;
};
