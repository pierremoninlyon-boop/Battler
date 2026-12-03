#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/ABSquadState.h"
#include "Simulation/ABSoldierState.h"
#include "Simulation/ABProjectile.h"
#include "ABBattleSubsystem.generated.h"

class UABArmyPreset;
class UABBehaviorTuning;
class AABDeploymentZone;
class AABSquadActor;

struct FABWeaponStats;

// Un coup qui porte (arme ou flèche), avant l'armure.
struct FABHit
{
	float Damage = 0.f;
	EABDamageType Type = EABDamageType::Cut;
	EABBodyZone Zone = EABBodyZone::Torso;
	float GapFactor = 0.5f;		// facilité à trouver les défauts de l'armure (expérience + arme)
	bool bUnseen = false;		// la victime ne l'a pas vu venir
};

DECLARE_MULTICAST_DELEGATE(FABOnBattleReset);
// Une flèche s'est plantée. VictimId = le soldat touché (INDEX_NONE : sol ou bouclier). bWounded : il est blessé.
DECLARE_MULTICAST_DELEGATE_ThreeParams(FABOnArrow, int32 /*ShooterId*/, int32 /*VictimId*/, bool /*bWounded*/);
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
	const TArray<FABProjectile>& GetProjectiles() const { return Projectiles; }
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
	// Un coup qui porte : l'armure de la zone touchée en arrête une part (couche par couche, de l'extérieur
	// vers l'intérieur, sauf si le coup trouve un défaut), le reste blesse. Vrai si le soldat est blessé.
	bool ApplyDamage(FABSoldier& Victim, const FABHit& Hit);
	// Blessures : saignement, soldat sonné, pansement.
	void UpdateWounds(FABSoldier& S, float Dt);
	// À 0 PV : à terre, hors de combat.
	void Fall(FABSoldier& S);
	// L'arme dont il se sert au contact (arme principale, sinon arme d'appoint, sinon les poings).
	const FABWeaponStats& MeleeWeapon(const FABSoldier& S) const;
	EABBodyZone ChooseMeleeZone(const FABSoldier& Attacker, const FABSoldier& Defender, const FABWeaponStats& Weapon);
	float ZoneDamage(EABBodyZone Zone) const;
	// Bras blessé : attaque et défense × ce facteur.
	float ArmFactor(const FABSoldier& S) const;

	// Outils
	void UpdateSquads();
	void CheckEnd();
	bool IsRanged(const FABSoldier& S) const;
	// --- Projectiles ---
	// Le bouclier d'un soldat, objet réel : centre, normale (face avant) et demi-taille. Faux s'il n'en a pas.
public:
	bool GetShield(const FABSoldier& S, FVector& OutCenter, FVector& OutNormal, float& OutHalfSize) const;
	// Ecart type du cône de précision (degrés). bAssumeSteady : comme s'il était déjà posé.
	float AimSpread(const FABSoldier& S, bool bAssumeSteady) const;
private:
	void UpdateProjectiles(float Dt);
	bool Launch(FABSoldier& S, const FABSoldier& Target);	// faux = trajectoire bloquée, pas de tir
	// Angle de tir (degrés) pour atteindre un point à Dist et à la hauteur Z. bHigh : la solution haute (en cloche).
	bool SolvePitch(const FABSoldier& S, float Dist, float TargetZ, bool bHigh, float& OutPitch) const;
	// Suit une trajectoire sans la tirer. Renvoie le soldat touché en premier (son corps, ou son bouclier si bOutShield), INDEX_NONE : le sol.
	int32 TraceFlight(const FABSoldier& S, float Yaw, float Pitch, int32 OnlyTargetId, bool& bOutShield) const;
	float EstimateHitChance(const FABSoldier& S, const FABSoldier& Target) const;
	void ProjectileImpact(FABProjectile& P, FABSoldier* Victim);
	// Le segment A→B touche-t-il le corps (cylindre) ou le bouclier du soldat ? OutT : fraction du segment.
	bool SegmentHitsBody(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const;
	bool SegmentHitsShield(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const;
	float BodyRadius(const FABSoldier& S) const;
	float BodyHeight(const FABSoldier& S) const;
	const UABTroopData* TroopOf(const FABSoldier& S) const;
	FVector2D FleePoint(const FABSoldier& S) const;
	float BaseMorale(const FABSoldier& S) const;

	UPROPERTY() TArray<FABSquadState> Squads;
	UPROPERTY() TArray<FABSoldier> Soldiers;
	UPROPERTY() TArray<FABProjectile> Projectiles;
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
