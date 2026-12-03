#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ABBehaviorTuning.generated.h"

// Tous les réglages du comportement et du combat, au même endroit.
// Crée un Data Asset de ce type dans l'éditeur (Miscellaneous → Data Asset → ABBehaviorTuning),
// choisis-le dans ABBattleSetup → Tuning, et règle en regardant les batailles, sans recompiler.
// Sans asset, ce sont les valeurs ci-dessous qui servent.
// Distances en cm (100 = 1 m), durées en secondes, moral sur 100.
UCLASS(BlueprintType)
class AUTOBATTLER_API UABBehaviorTuning : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// ---------- Décisions ----------

	// Temps de réaction : une escouade revoit sa cible et son chemin toutes les X secondes.
	UPROPERTY(EditAnywhere, Category = "Décisions") float DecisionInterval = 0.5f;

	// Une escouade revoit si elle obéit toutes les X secondes (pour ne pas changer d'avis sans arrêt).
	UPROPERTY(EditAnywhere, Category = "Décisions") float ObedienceInterval = 5.f;

	// Faux (premier jalon) : chaque escouade connaît la position de tous les ennemis.
	// Vrai : elle ne réagit qu'aux ennemis vus par son camp (VisionRange de chaque troupe).
	UPROPERTY(EditAnywhere, Category = "Décisions") bool bUseVisionRange = false;

	// Bonus de score pour garder la même cible (évite de changer de cible à chaque décision).
	UPROPERTY(EditAnywhere, Category = "Décisions") float KeepTargetBonus = 1.5f;
	// Bonus pour une cible dont on verrait le flanc ou le dos.
	UPROPERTY(EditAnywhere, Category = "Décisions") float FlankTargetBonus = 2.f;
	// Bonus pour une cible « X » (ordre « évite le conflit sauf contre X »).
	UPROPERTY(EditAnywhere, Category = "Décisions") float PreferredTargetBonus = 3.f;
	// Bonus pour un tireur, si la cible est déjà à portée.
	UPROPERTY(EditAnywhere, Category = "Décisions") float InRangeTargetBonus = 5.f;

	// « Tenir position » : une troupe de mêlée ne va chercher que les ennemis à moins de X de son point.
	UPROPERTY(EditAnywhere, Category = "Décisions") float HoldEngageRadius = 3500.f;

	// On ne poursuit une troupe en fuite que si elle est à moins de X.
	UPROPERTY(EditAnywhere, Category = "Décisions") float PursuitRadius = 4000.f;

	// ---------- Obéissance (les ordres sont des suggestions) ----------

	UPROPERTY(EditAnywhere, Category = "Obéissance") float BaseObedience = 0.75f;
	UPROPERTY(EditAnywhere, Category = "Obéissance") float ExperienceObedience = 0.3f;	// × expérience (0 à 1)
	UPROPERTY(EditAnywhere, Category = "Obéissance") float OfficerObedience = 0.3f;		// si l'officier est vivant
	// Le moral ne fait désobéir qu'en dessous de cette valeur.
	UPROPERTY(EditAnywhere, Category = "Obéissance") float ObedienceMoraleRef = 60.f;
	UPROPERTY(EditAnywhere, Category = "Obéissance") float MoraleDisobedience = 0.6f;	// × (manque de moral / ref)
	UPROPERTY(EditAnywhere, Category = "Obéissance") float LossesDisobedience = 0.6f;	// × part de l'effectif perdue
	// En désobéissant, une troupe sous ce moral devient prudente (« évite le conflit »).
	UPROPERTY(EditAnywhere, Category = "Obéissance") float CautiousMorale = 40.f;

	// ---------- Officier ----------

	// Le lancier avec officier passe en hérisson si une cavalerie ennemie est à moins de X.
	UPROPERTY(EditAnywhere, Category = "Officier") float OfficerCavalryAlert = 5000.f;
	// Chance que l'officier soit parmi les tués (1 = autant qu'un soldat, 0,5 = deux fois moins).
	UPROPERTY(EditAnywhere, Category = "Officier") float OfficerExposure = 0.7f;
	UPROPERTY(EditAnywhere, Category = "Officier") float OfficerDeathMorale = 15.f;

	// ---------- Déplacement ----------

	// Vitesse de marche selon la formation (× WalkSpeed de la troupe).
	UPROPERTY(EditAnywhere, Category = "Déplacement") float LineSpeed = 0.85f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float ColumnSpeed = 1.f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float HedgehogSpeed = 0.25f;
	// Vitesse en cédant du terrain (× WalkSpeed).
	UPROPERTY(EditAnywhere, Category = "Déplacement") float GiveGroundSpeed = 0.4f;

	// Vitesse de rotation (degrés par seconde).
	UPROPERTY(EditAnywhere, Category = "Déplacement") float InfantryTurnRate = 60.f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float CavalryTurnRate = 120.f;

	// Distance de contournement « hors de portée de charge ».
	UPROPERTY(EditAnywhere, Category = "Déplacement") float AvoidChargeDistance = 4000.f;
	// Distance de contournement « hors de portée de tir ».
	UPROPERTY(EditAnywhere, Category = "Déplacement") float AvoidRangeDistance = 25000.f;
	// « Évite le conflit » : distance gardée avec les ennemis qui ne sont pas des cibles.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float AvoidConflictDistance = 2500.f;
	// Force du contournement (plus haut = détour plus large).
	UPROPERTY(EditAnywhere, Category = "Déplacement") float AvoidStrength = 2.f;

	// Une troupe en fuite quitte le terrain à X derrière le centre de sa zone.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float FleeExitDistance = 6000.f;

	// ---------- Mêlée ----------

	// Deux blocs sont au contact si l'écart entre eux est sous X.
	UPROPERTY(EditAnywhere, Category = "Mêlée") float ContactGap = 150.f;
	// Pertes par seconde et par soldat qui frappe (avant attaque/défense/armure).
	UPROPERTY(EditAnywhere, Category = "Mêlée") float MeleeLethality = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Mêlée") float FlankDamage = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Mêlée") float RearDamage = 2.f;
	// Part des soldats qui peuvent frapper si l'escouade est prise de flanc / de dos.
	UPROPERTY(EditAnywhere, Category = "Mêlée") float StrikersWhenFlanked = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Mêlée") float StrikersWhenRear = 0.3f;
	// Une troupe en fuite ne se défend presque plus (× défense).
	UPROPERTY(EditAnywhere, Category = "Mêlée") float FleeingDefense = 0.3f;
	// Le hérisson multiplie l'anti-cavalerie.
	UPROPERTY(EditAnywhere, Category = "Mêlée") float HedgehogAntiCavalry = 1.5f;

	// ---------- Charge ----------

	// On passe au pas de course à moins de X de la cible.
	UPROPERTY(EditAnywhere, Category = "Charge") float ChargeStartDistance = 3000.f;
	// Une charge demande de l'élan : elle doit partir d'au moins X de la cible.
	UPROPERTY(EditAnywhere, Category = "Charge") float ChargeMinRunUp = 1000.f;
	// Il faut arriver à au moins cette part de la vitesse de course pour que l'impact compte.
	UPROPERTY(EditAnywhere, Category = "Charge") float ChargeMinSpeed = 0.6f;
	// Pertes immédiates à l'impact : soldats du premier rang × ChargeBonus × ce facteur.
	UPROPERTY(EditAnywhere, Category = "Charge") float ChargeImpact = 0.05f;
	// Charge de cavalerie : coup au moral de la troupe chargée.
	UPROPERTY(EditAnywhere, Category = "Charge") float CavalryChargeMoraleFront = 15.f;
	UPROPERTY(EditAnywhere, Category = "Charge") float CavalryChargeMoraleFlank = 25.f;
	UPROPERTY(EditAnywhere, Category = "Charge") float CavalryChargeMoraleHedgehog = 5.f;
	// Charge d'infanterie : coup au moral de la troupe chargée.
	UPROPERTY(EditAnywhere, Category = "Charge") float InfantryChargeMorale = 5.f;
	// Charge de cavalerie retournée par des lanciers de face : coup au moral des cavaliers / des lanciers.
	UPROPERTY(EditAnywhere, Category = "Charge") float RepelledChargeMorale = 10.f;
	UPROPERTY(EditAnywhere, Category = "Charge") float RepellingSpearMorale = 5.f;

	// La cavalerie reste au contact tant que son moral n'a pas baissé de X depuis l'impact, puis se dégage.
	UPROPERTY(EditAnywhere, Category = "Charge") float CavalryDisengageMoraleDrop = 10.f;
	// Elle se dégage sur X avant de recharger.
	UPROPERTY(EditAnywhere, Category = "Charge") float CavalryDisengageDistance = 5000.f;

	// ---------- Tir ----------

	// Chance de toucher par tireur, à bout portant et à portée maximale (tir en cloche, peu précis).
	UPROPERTY(EditAnywhere, Category = "Tir") float NearHitChance = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Tir") float FarHitChance = 0.05f;
	// Un tué pour X touches, avant armure.
	UPROPERTY(EditAnywhere, Category = "Tir") float ArrowLethality = 0.6f;
	// Armure contre les flèches : pertes / (1 + Armure / X).
	UPROPERTY(EditAnywhere, Category = "Tir") float ArrowArmorDivisor = 3.f;
	// Les tireurs ne tirent plus au corps à corps.
	UPROPERTY(EditAnywhere, Category = "Tir") bool bNoShootingInMelee = true;

	// ---------- Moral ----------

	// −X par 1 % de l'effectif perdu.
	UPROPERTY(EditAnywhere, Category = "Moral") float MoralePerPercentLost = 1.f;
	UPROPERTY(EditAnywhere, Category = "Moral") float FlankedMoralePerSecond = 2.f;
	UPROPERTY(EditAnywhere, Category = "Moral") float RearMoralePerSecond = 4.f;
	// Une troupe alliée fuit à moins de X : −Y, une fois.
	UPROPERTY(EditAnywhere, Category = "Moral") float AllyFleeRadius = 3000.f;
	UPROPERTY(EditAnywhere, Category = "Moral") float AllyFleeMorale = 10.f;
	// Sous les flèches sans pouvoir répondre.
	UPROPERTY(EditAnywhere, Category = "Moral") float UnderFireMoralePerSecond = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Moral") float UnderFireMemory = 7.f;
	// Alliés en bon ordre à moins de X : +Y par seconde (jusqu'au moral de base).
	UPROPERTY(EditAnywhere, Category = "Moral") float AllySupportRadius = 2000.f;
	UPROPERTY(EditAnywhere, Category = "Moral") float AllySupportPerSecond = 0.5f;
	// Hors de danger depuis X secondes : +Y par seconde (jusqu'au moral de base).
	UPROPERTY(EditAnywhere, Category = "Moral") float SafeDelay = 10.f;
	UPROPERTY(EditAnywhere, Category = "Moral") float SafeRecoveryPerSecond = 1.f;
	// Un ennemi à moins de X compte comme un danger.
	UPROPERTY(EditAnywhere, Category = "Moral") float DangerRadius = 3000.f;
	// L'expérience amortit les pertes de moral : × (1 − expérience × X).
	UPROPERTY(EditAnywhere, Category = "Moral") float ExperienceDamping = 0.5f;
	// Expérience gagnée par seconde de mêlée.
	UPROPERTY(EditAnywhere, Category = "Moral") float ExperienceGainPerSecond = 0.002f;

	// ---------- Céder du terrain, fuir ----------

	// On perd l'échange si notre moral est plus bas que celui de l'adversaire de plus de X...
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float MoraleMargin = 5.f;
	// ... ou si on perd ses hommes plus vite que lui de plus de X (part de l'effectif sur ~10 s).
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float LossRateMargin = 0.05f;
	// Mémoire des pertes, en secondes.
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float LossMemory = 10.f;
	// Céder avec un moral sous X = fuir au lieu de reculer en ordre.
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float FleeMorale = 30.f;
	// Hors mêlée, une troupe sous ce moral fuit quand même (pluie de flèches, panique).
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float PanicMorale = 10.f;
	// Une troupe qui recule redevient ferme après X secondes sans perdre l'échange.
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float RecoverDelay = 3.f;
	// Archers au contact : ils reculent si leur moral est sous X (sinon ils se battent).
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float RangedStandMorale = 55.f;

	// Sacrifice : seule une troupe au moral de base ≥ X ou à l'expérience ≥ Y peut choisir de tenir jusqu'au bout.
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float SacrificeMinBaseMorale = 75.f;
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float SacrificeMinExperience = 0.8f;
	UPROPERTY(EditAnywhere, Category = "Recul et fuite") float SacrificeChance = 0.5f;
};
