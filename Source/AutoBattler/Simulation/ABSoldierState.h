#pragma once

#include "CoreMinimal.h"
#include "Data/ABEquipment.h"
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
	Bandage		UMETA(DisplayName = "Se bande"),		// saigne trop : sort de la ligne pour se bander, puis revient
	Down		UMETA(DisplayName = "Hors de combat"),	// à terre (0 PV) : survit à la bataille, sauf si on l'achève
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
	// Équipement, tiré au déploiement : aucun soldat n'est équipé pareil (voir Data/ABEquipment.cpp).
	UPROPERTY(BlueprintReadOnly) EABWeaponSize WeaponSize = EABWeaponSize::OneHand;
	UPROPERTY(BlueprintReadOnly) EABWeaponHead WeaponHead = EABWeaponHead::Plain;
	UPROPERTY(BlueprintReadOnly) EABShieldType Shield = EABShieldType::None;
	UPROPERTY(BlueprintReadOnly) float ShieldSolidity = 0.f;	// à 0 le bouclier casse
	UPROPERTY(BlueprintReadOnly) bool bCarriesPavise = false;	// pavois sur le dos (protège le dos)
	UPROPERTY(BlueprintReadOnly) int32 PaviseId = INDEX_NONE;	// pavois qu'il a posé devant lui
	// Blessures (graduation du score de blessure).
	UPROPERTY(BlueprintReadOnly) float BleedRate = 0.f;		// PV perdus par seconde
	UPROPERTY(BlueprintReadOnly) float StunTimer = 0.f;		// sonné encore X secondes (ne frappe plus, se défend mal, titube)
	UPROPERTY(BlueprintReadOnly) float KnockdownTimer = 0.f;	// à terre encore X secondes (ne bouge ni ne frappe)
	UPROPERTY(BlueprintReadOnly) bool bCrawling = false;		// jambes : il est tombé et ne peut plus que se traîner
	UPROPERTY(BlueprintReadOnly) float Exhaustion = 0.f;	// épuisement physique et nerveux, de 0 (frais) à 100 (brisé)
	UPROPERTY(BlueprintReadOnly) float Experience = 0.4f;	// 0 = recrue, 1 = vétéran
	UPROPERTY(BlueprintReadOnly) int32 TargetId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) bool bFrontRank = false;	// aucun allié devant lui : c'est lui qui prend les coups
	UPROPERTY(BlueprintReadOnly) bool bHearsOfficer = false;	// a entendu et compris le dernier ordre
	UPROPERTY(BlueprintReadOnly) bool bShieldUp = false;		// bouclier levé : protégé des flèches, mais plus lent et voit moins
	UPROPERTY(BlueprintReadOnly) bool bCharging = false;		// court sur l'ennemi : frappe fort à l'impact, mais se défend mal
	UPROPERTY(BlueprintReadOnly) bool bBraced = false;			// attend la charge de pied ferme
	UPROPERTY(BlueprintReadOnly) float HitEstimate = 0.f;		// archer : chance qu'il s'estime avoir de toucher sa cible
	UPROPERTY(BlueprintReadOnly) bool bSidearm = false;		// lancier : a lâché sa lance pour son arme secondaire
	// Lancier : lance couchée (pointe vers l'avant : il peut frapper, mais avance et tourne lentement)
	// ou levée (il se déplace normalement, mais ne peut pas attaquer).
	UPROPERTY(BlueprintReadOnly) bool bSpearLowered = false;

	// --- Mémoire interne ---
	float DecisionTimer = 0.f;
	float AttackTimer = 0.f;
	float ReloadTimer = 0.f;
	int32 Ammo = 0;
	float CalmTimer = 0.f;			// temps sans ennemi vu de près
	float ArrowAlertTimer = 0.f;	// des flèches sont tombées près de lui il y a peu
	float SteadyTime = 0.f;			// depuis combien de temps il est immobile
	int32 StillShots = 0;			// archer : flèches tirées d'affilée sans bouger (bonus d'immobilité)
	float BreakPoint = 80.f;		// au-dessus de cet épuisement il fuit : propre à chacun, pour que tous ne lâchent pas en même temps
	float Threat = 0.f;				// danger perçu à la dernière décision (0 à 1 et plus) : ennemis vus, contact
	int32 NearbyAllies = 0;			// camarades debout à moins de CrowdRadius, à la dernière décision
	bool bStruck = false;			// a frappé ce pas-ci (effort ; pas de repos)
	float PauseTimer = 0.f;			// archer : s'arrête un instant pour une volée en cloche
	bool bPosted = false;			// archer : a trouvé sa place de tir, il y reste tant qu'il touche assez
	int32 MissStreak = 0;			// archer : flèches ratées d'affilée (remis à zéro dès qu'il touche un ennemi)
	float Speed = 0.f;				// cm/s ce pas-ci
	float TerrainFatigue = 1.f;		// multiplicateur de fatigue de marche : sol et pente de ce pas-ci
	FVector2D Goal = FVector2D::ZeroVector;	// où il veut aller
	bool bRun = false;
	bool bBackward = false;			// recule en gardant la face à l'ennemi
	float FaceYaw = 0.f;			// orientation voulue
	bool bHasFaceYaw = false;
	// Armure de chaque zone (0 à 75). Armor = ce qui protège maintenant ; ArmorBase = sans les dégâts temporaires.
	float Armor[ABZoneCount] = { 0.f, 0.f, 0.f, 0.f };
	float ArmorBase[ABZoneCount] = { 0.f, 0.f, 0.f, 0.f };
	float ArmorTempLoss[ABZoneCount] = { 0.f, 0.f, 0.f, 0.f };	// sangle coupée, pièce qui pend : se répare à l'écart
	bool ArmorHandicap[ABZoneCount] = { false, false, false, false };	// pièce faussée qui gêne (visière, cubitière...)
	bool ArmorRemoved[ABZoneCount] = { false, false, false, false };		// il a retiré la pièce gênante
	float RepairTimer = 0.f;		// temps passé à l'écart de la mêlée à réparer ou retirer une pièce
	float PaviseTimer = 0.f;		// temps passé à poser, relever ou reprendre son pavois (il ne bouge pas)
	float Weight = 0.f;				// points de poids : % de vitesse en moins
	// Effets passagers des coups.
	float StaggerTimer = 0.f;		// repoussé : recule d'un pas
	float WindedTimer = 0.f;		// souffle coupé : ne frappe plus
	float GuardDownTimer = 0.f;		// garde baissée : pare mal
	float ArmWeakTimer = 0.f;		// bras engourdi : frappe moins bien (ArmWeakAmount)
	float ArmWeakAmount = 0.f;
	float SlowTimer = 0.f;			// trébuche, jambe touchée : ralenti (SlowAmount)
	float SlowAmount = 0.f;
	// Blessures durables : part de force (bras) ou de vitesse (jambes) perdue jusqu'à la fin de la bataille.
	float ArmInjury = 0.f;
	float LegInjury = 0.f;
	float BandageTimer = 0.f;		// temps passé à se bander, une fois à l'écart
	// Lancier : son arme secondaire (tirée au déploiement), et depuis combien de temps l'ennemi est sous sa pointe.
	EABWeaponSize SidearmSize = EABWeaponSize::Short;
	EABWeaponHead SidearmHead = EABWeaponHead::Plain;
	float TooCloseTimer = 0.f;
	float SpearSwitchTimer = 0.f;	// il couche ou relève sa lance : il ne frappe pas pendant ce temps
	// Cavalier : il dégage pour se reformer (temps restant, point de ralliement) ; troupe qu'il a refusé de charger.
	float DisengageTimer = 0.f;
	FVector2D RegroupPoint = FVector2D::ZeroVector;
	int32 RefusedSquadId = INDEX_NONE;
	float RefuseTimer = 0.f;
	bool bOrbiting = false;		// cavalier : il tourne autour d'archers trop bien gardés, en attendant une brèche
	bool bChargeLanded = false;		// sa charge a frappé : contre une troupe qui tient, il dégage
	int32 NearestSeenEnemy = INDEX_NONE;
	int32 ReaimCounter = 0;		// archer : décisions prises, pour ne refaire le tour des cibles qu'une fois sur quatre
	bool bSeesEnemy = false;		// voit lui-même un ennemi (et non par le cri d'un voisin)
	float AlertTimer = 0.f;			// un voisin a crié : il se tourne vers AlertTargetId pendant ce temps
	int32 AlertTargetId = INDEX_NONE;
	float CryTimer = 0.f;			// attend avant de crier à nouveau
	// Affichage seulement (jamais lu par la simulation) : moment de son dernier coup porté, pour le geste d'élan.
	float LastStrikeTime = -100.f;
	float NearestSeenEnemyDist = 0.f;

	// « Debout sur le terrain » : ni à terre, ni mort, ni sorti. Un soldat à terre ne compte plus dans le combat.
	bool IsAlive() const { return Act != EABSoldierAct::Dead && Act != EABSoldierAct::Down && Act != EABSoldierAct::Gone; }
	// Tombé : à terre (hors de combat) ou mort.
	bool IsFallen() const { return Act == EABSoldierAct::Dead || Act == EABSoldierAct::Down; }
	float ArmorAt(EABBodyZone Zone) const { return Armor[static_cast<int32>(Zone)]; }
	bool IsActive() const { return IsAlive() && Act != EABSoldierAct::Flee && Act != EABSoldierAct::Ready; }
};
