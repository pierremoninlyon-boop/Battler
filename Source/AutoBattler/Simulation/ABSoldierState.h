#pragma once

#include "CoreMinimal.h"
#include "ABSoldierState.generated.h"

// La place d'un soldat dans sa troupe. Avec son arme (le type de troupe), elle fait son rôle.
UENUM(BlueprintType)
enum class EABPlace : uint8
{
	Fighter		UMETA(DisplayName = "Combattant"),		// premier rang ou rangs arrière : ça se décide sur le terrain
	Officer		UMETA(DisplayName = "Officier")			// vision large, donne des ordres à portée de voix
};

// Ce que fait le soldat en ce moment.
UENUM(BlueprintType)
enum class EABSoldierAct : uint8
{
	Ready		UMETA(DisplayName = "Prêt"),			// avant la bataille
	Hold		UMETA(DisplayName = "Tient"),			// reste près de sa troupe
	Advance		UMETA(DisplayName = "Avance"),
	Engage		UMETA(DisplayName = "Va au contact"),
	Fight		UMETA(DisplayName = "Combat"),
	Shoot		UMETA(DisplayName = "Tire"),
	FallBack	UMETA(DisplayName = "Recule"),			// recule en faisant face (ordre ou peur)
	Flee		UMETA(DisplayName = "Fuit"),
	Dead		UMETA(DisplayName = "Mort"),
	Gone		UMETA(DisplayName = "Sorti du terrain")
};

// Un soldat. La simulation ne manipule que ça ; l'affichage le lit.
USTRUCT(BlueprintType)
struct FABSoldier
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 Id = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 SquadId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) int32 Team = 0;
	UPROPERTY(BlueprintReadOnly) EABPlace Place = EABPlace::Fighter;
	UPROPERTY(BlueprintReadOnly) EABSoldierAct Act = EABSoldierAct::Ready;

	UPROPERTY(BlueprintReadOnly) FVector2D Position = FVector2D::ZeroVector;		// cm
	UPROPERTY(BlueprintReadOnly) FVector2D PrevPosition = FVector2D::ZeroVector;	// au pas précédent, pour lisser l'affichage
	UPROPERTY(BlueprintReadOnly) float Facing = 0.f;								// degrés, 0 = +X monde

	UPROPERTY(BlueprintReadOnly) float HitPoints = 100.f;	// points de vie
	UPROPERTY(BlueprintReadOnly) float ArmorLeft = 0.f;		// armure restante : dégâts retirés à chaque coup, s'use à force d'encaisser
	UPROPERTY(BlueprintReadOnly) float Morale = 50.f;		// sur 100
	UPROPERTY(BlueprintReadOnly) float Stress = 0.f;		// tension, de 0 (calme) à 1 (panique / mêlée)
	UPROPERTY(BlueprintReadOnly) float Experience = 0.4f;	// 0 = recrue, 1 = vétéran
	UPROPERTY(BlueprintReadOnly) int32 TargetId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) bool bFrontRank = false;	// aucun allié devant lui : c'est lui qui prend les coups
	UPROPERTY(BlueprintReadOnly) bool bHearsOfficer = false;	// a entendu et compris le dernier ordre
	UPROPERTY(BlueprintReadOnly) bool bShieldUp = false;		// bouclier levé : protégé des flèches, mais plus lent et voit moins
	UPROPERTY(BlueprintReadOnly) bool bCharging = false;		// court sur l'ennemi : frappe fort à l'impact, mais se défend mal
	UPROPERTY(BlueprintReadOnly) bool bBraced = false;			// attend la charge de pied ferme
	UPROPERTY(BlueprintReadOnly) float HitEstimate = 0.f;		// archer : chance qu'il s'estime avoir de toucher sa cible

	// --- Mémoire interne ---
	float DecisionTimer = 0.f;
	float AttackTimer = 0.f;
	float ReloadTimer = 0.f;
	int32 Ammo = 0;
	float Danger = 0.f;				// danger perçu à la dernière décision (0 à 1), vers lequel tend la tension
	float StressImpulse = 0.f;		// coups, flèches : font monter la tension d'un coup
	float CalmTimer = 0.f;			// temps sans ennemi vu de près
	float ArrowAlertTimer = 0.f;	// des flèches sont tombées près de lui il y a peu
	float SteadyTime = 0.f;			// depuis combien de temps il est immobile
	float FleeThreshold = 20.f;		// sous ce moral il fuit : propre à chacun, pour que tous ne lâchent pas en même temps
	float Threat = 0.f;				// danger venu des ennemis seuls (sans le moral), pour savoir s'il est au calme
	float PauseTimer = 0.f;			// archer : s'arrête un instant pour une volée en cloche
	bool bPosted = false;			// archer : a trouvé sa place de tir tendu, il n'en bouge plus
	float Speed = 0.f;				// cm/s ce pas-ci
	FVector2D Goal = FVector2D::ZeroVector;	// où il veut aller
	bool bRun = false;
	bool bBackward = false;			// recule en gardant la face à l'ennemi
	float FaceYaw = 0.f;			// orientation voulue
	bool bHasFaceYaw = false;
	int32 NearestSeenEnemy = INDEX_NONE;
	float NearestSeenEnemyDist = 0.f;

	bool IsAlive() const { return Act != EABSoldierAct::Dead && Act != EABSoldierAct::Gone; }
	bool IsActive() const { return IsAlive() && Act != EABSoldierAct::Flee && Act != EABSoldierAct::Ready; }
};
