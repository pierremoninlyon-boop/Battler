#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ABBehaviorTuning.generated.h"

// Tous les réglages du comportement des soldats, au même endroit.
// Crée un Data Asset de ce type dans l'éditeur (Miscellaneous → Data Asset → ABBehaviorTuning),
// choisis-le dans ABBattleSetup → Tuning, et règle en regardant les batailles, sans recompiler.
// Sans asset, ce sont les valeurs ci-dessous qui servent.
// Distances en cm (100 = 1 m), durées en secondes, épuisement sur 100.
UCLASS(BlueprintType)
class AUTOBATTLER_API UABBehaviorTuning : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// ---------- Vision ----------
	// Le soldat voit net dans un cône devant lui (« focus »). Au-delà, sur les côtés,
	// sa vision périphérique porte de moins en moins loin jusqu'à la limite, puis il ne voit plus rien (le dos).
	// Le cône et la portée passent progressivement des valeurs « calme » aux valeurs « tendu »
	// quand l'épuisement monte de 0 à 100.

	UPROPERTY(EditAnywhere, Category = "Vision") float CalmRange = 30000.f;
	UPROPERTY(EditAnywhere, Category = "Vision") float TenseRange = 400.f;
	UPROPERTY(EditAnywhere, Category = "Vision") float CalmFocusHalfAngle = 60.f;
	UPROPERTY(EditAnywhere, Category = "Vision") float TenseFocusHalfAngle = 20.f;
	UPROPERTY(EditAnywhere, Category = "Vision") float CalmPeripheryHalfAngle = 150.f;
	UPROPERTY(EditAnywhere, Category = "Vision") float TensePeripheryHalfAngle = 60.f;
	// Portée au bord de la vision périphérique (× portée du focus).
	UPROPERTY(EditAnywhere, Category = "Vision") float PeripheryEdgeRange = 0.1f;
	// Ce qui est à moins de X est senti même dans le dos (contact, bruit, souffle des voisins).
	UPROPERTY(EditAnywhere, Category = "Vision") float SenseRadius = 250.f;
	// L'expérience garde une vision efficace plus longtemps : épuisement vu × (1 − expérience × X).
	UPROPERTY(EditAnywhere, Category = "Vision") float ExperienceVision = 0.5f;
	// L'officier garde une vision globale : épuisement vu × X.
	UPROPERTY(EditAnywhere, Category = "Vision") float OfficerVision = 0.2f;

	// ---------- Épuisement ----------
	// Une seule jauge par soldat, de 0 (frais) à 100 (brisé), qui mêle fatigue physique et nerveuse.
	// Elle monte avec l'effort, le danger et les chocs ; elle redescend au repos, jusqu'à un plancher fixé par les blessures.
	// Le corps faiblit en continu (vitesse, frappe, défense, vision, précision) ; le comportement change par paliers.

	// Un soldat revoit ce qu'il voit et ce qu'il fait toutes les X secondes (temps de réaction).
	UPROPERTY(EditAnywhere, Category = "Épuisement") float DecisionInterval = 0.3f;
	// Épuisement de départ : X × (1 − expérience), + 0 à StartSpread au hasard. Une recrue part déjà tendue, un vétéran frais.
	// Jamais sous le plancher (équipement).
	UPROPERTY(EditAnywhere, Category = "Épuisement") float StartExhaustion = 20.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement") float StartSpread = 5.f;

	// Effort, par seconde : courir, marcher. Frapper : par coup. Le tout × (1 + poids / X) : l'armure pèse.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float RunEffort = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float WalkEffort = 0.05f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float StrikeEffort = 1.2f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float WeightEffort = 50.f;
	// Danger vu, par seconde : danger perçu (0 à 1) × X.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float DangerExhaustion = 0.8f;
	// Un ennemi vu à moins de X est un danger (d'autant plus qu'il est proche).
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float DangerRadius = 3000.f;
	// Danger d'un ennemi tout proche ; plusieurs ennemis s'additionnent.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float DangerPerEnemy = 0.35f;
	// Au contact d'un ennemi.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float MeleeDanger = 0.7f;
	// Danger subi, d'un coup : coup paré ou arrêté par l'armure, flèche qui tombe à côté,
	// blessure (× sa gravité), coup venu d'un ennemi qu'on ne voyait pas (en plus).
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float ShakenExhaustion = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float ArrowNearExhaustion = 1.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float ArrowNearRadius = 400.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float WoundExhaustion = 7.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float UnseenHitExhaustion = 6.f;
	// Chocs : voir tomber un camarade (moins s'il est loin), le voir fuir, perdre son officier (à portée de voix).
	// Voir tomber un ennemi soulage : − X.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float AllyDeathExhaustion = 4.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float AllyFleeExhaustion = 3.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float OfficerDeathExhaustion = 10.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float EnemyDeathRelief = 1.f;
	// Ces scènes touchent ceux qui les voient à moins de X ; tout près (moins de CloseEventRadius), même sans les voir.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float AllyEventRadius = 1500.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float CloseEventRadius = 500.f;
	// Ce qui freine la montée (multiplié) : l'expérience × (1 − expérience × X), être officier × Y,
	// entendre son officier × Z, avoir au moins 3 camarades à moins de CrowdRadius × W.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float ExperienceBrake = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float OfficerBrake = 0.7f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float HearsOfficerBrake = 0.8f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float CrowdBrake = 0.85f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Montée") float CrowdRadius = 300.f;

	// Repos : sans ennemi menaçant en vue depuis CalmDelay et sans courir ni frapper, − X par seconde
	// (× OfficerRallyFactor s'il entend ou voit près de lui son officier).
	UPROPERTY(EditAnywhere, Category = "Épuisement|Repos") float RestRecovery = 2.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Repos") float CalmDelay = 3.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Repos") float OfficerRallyFactor = 2.f;
	// Plancher : le repos ne fait pas descendre sous poids de l'équipement × X + (part des points de vie perdus) × Y.
	// Une armure lourde ne se repose jamais tout à fait.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Repos") float WeightFloor = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Repos") float WoundFloor = 50.f;

	// Le corps faiblit en continu, à 100 d'épuisement : vitesse − X, attaque et défense − Y,
	// cône de tir élargi × (1 + Z). La vision se resserre aussi (voir Vision).
	UPROPERTY(EditAnywhere, Category = "Épuisement|Effets") float ExhaustedSpeed = 0.35f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Effets") float ExhaustedStrength = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Effets") float ExhaustedSpread = 1.5f;

	// Paliers de comportement.
	// Sous X, il contre-charge face à une charge ; l'officier crie « Chargez ! » si la moyenne de sa troupe est sous Y.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float CounterChargeExhaustion = 35.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float ChargeExhaustion = 40.f;
	// Archers au contact : ils se battent sous X, sinon ils s'écartent.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float ArcherStandExhaustion = 55.f;
	// Au-dessus de X, il recule (en faisant face) s'il est au contact. C'est aussi une proie pour la cavalerie.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float FallBackExhaustion = 60.f;
	// L'officier fait reculer ses hommes d'armes au contact si la moyenne de sa troupe dépasse X.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float OrderedFallBackExhaustion = 65.f;
	// Au-dessus de X, il n'entend plus les ordres.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float DeafExhaustion = 75.f;
	// Rupture : il fuit au-dessus de son propre seuil, BreakExhaustion ± X au hasard, + expérience × X.
	// Ainsi une troupe ne lâche pas d'un bloc : les plus fragiles partent d'abord.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float BreakExhaustion = 80.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float BreakSpread = 8.f;
	// Un fuyard se rallie une fois redescendu sous X, s'il ne voit plus de danger depuis RallyDelay.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float RallyExhaustion = 60.f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float RallyDelay = 5.f;
	// Départs isolés : au-dessus de LeaveExhaustion, un blessé peut quitter la troupe seul, sans attendre la déroute.
	// Chance par seconde = X × (part des points de vie perdus) × (avancée entre LeaveExhaustion et son seuil de rupture).
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float LeaveRate = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float LeaveExhaustion = 45.f;
	// Défaite : un camp a perdu quand X de ses soldats encore en vie (0,8 = 80 %) sont en fuite ou ont quitté le terrain.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float RoutFraction = 0.8f;
	// Les fuyards s'éparpillent : chacun part vers un point décalé de ± X sur le côté.
	UPROPERTY(EditAnywhere, Category = "Épuisement|Paliers") float FleeSpread = 3000.f;

	// ---------- Officier ----------

	UPROPERTY(EditAnywhere, Category = "Officier") float VoiceRange = 2000.f;
	// L'officier se tient X derrière le centre de ses hommes : dans la ligne, juste en retrait.
	UPROPERTY(EditAnywhere, Category = "Officier") float OfficerSetBack = 130.f;
	// Un officier à cheval se tient X × la demi-longueur de la box devant le centre de ses hommes (0 = au centre) et galope pour y rester.
	UPROPERTY(EditAnywhere, Category = "Officier", meta = (ClampMin = "0", ClampMax = "1")) float MountedOfficerAhead = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Officier") float ShoutInterval = 1.f;
	// Rythme variable : entre ShoutNearDistance et ShoutFarDistance du plus proche ennemi vu, le délai passe de ShoutInterval à ShoutIntervalFar.
	UPROPERTY(EditAnywhere, Category = "Officier") float ShoutIntervalFar = 3.f;
	UPROPERTY(EditAnywhere, Category = "Officier") float ShoutNearDistance = 3000.f;
	UPROPERTY(EditAnywhere, Category = "Officier") float ShoutFarDistance = 12000.f;
	// Un ordre est maintenu au moins X secondes avant d'en changer (sauf « Reculez ! », immédiat) : évite qu'il hésite.
	UPROPERTY(EditAnywhere, Category = "Officier") float MinShoutTime = 3.f;
	// Archers : l'officier fait reculer si de l'infanterie ennemie est à moins de X.
	UPROPERTY(EditAnywhere, Category = "Officier") float ArcherDangerDistance = 2500.f;
	UPROPERTY(EditAnywhere, Category = "Officier") float FallBackDistance = 1500.f;
	// Hommes d'armes : l'ennemi à moins de X sur le flanc, l'officier fait face à la menace.
	UPROPERTY(EditAnywhere, Category = "Officier") float TightenDistance = 3000.f;
	// « Serrez les rangs ! » (et lances couchées face à la cavalerie) seulement devant une vraie masse de cavaliers :
	// au moins TightenRiders cavaliers ennemis actifs à moins de TightenRadius du centre de la troupe.
	UPROPERTY(EditAnywhere, Category = "Officier") int32 TightenRiders = 4;
	UPROPERTY(EditAnywhere, Category = "Officier") float TightenRadius = 1500.f;

	// ---------- Déplacement ----------

	// Distance minimale entre deux soldats.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float PersonalSpace = 90.f;
	// Lien lâche : un soldat plus loin que X du centre de sa troupe revient vers elle.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float CohesionRadius = 500.f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float TightCohesionRadius = 250.f;
	// « Serrez les rangs ! » : le bloc (resserré à TightCohesionRadius) continue d'avancer, à X de sa vitesse.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float TightenSpeed = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float CohesionWeight = 1.f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float SeparationWeight = 2.f;
	UPROPERTY(EditAnywhere, Category = "Déplacement") float TurnRate = 200.f;		// degrés par seconde
	// Les hommes d'armes chargent (courent) à moins de X de leur cible.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float ChargeDistance = 1500.f;
	// Un soldat de mêlée va chercher un ennemi qu'il voit à moins de X.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float EngageDistance = 6000.f;
	// Hommes d'armes : sans ennemi en vue, ils marchent vers la zone ennemie ; arrivés à moins de X, ils s'arrêtent et regardent autour.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float ArrivalDistance = 500.f;
	// Un fuyard quitte le terrain à X derrière le centre de sa zone.
	UPROPERTY(EditAnywhere, Category = "Déplacement") float FleeExitDistance = 6000.f;

	// ---------- Combat ----------

	// Pris par un ennemi qu'il ne voit pas : défense × X.
	UPROPERTY(EditAnywhere, Category = "Combat") float UnseenDefense = 0.3f;
	// Gravité d'une blessure pour l'épuisement : WoundExhaustion × (dégâts / (points de vie × X)), entre 0,3 et 2 fois.
	UPROPERTY(EditAnywhere, Category = "Combat") float WoundReference = 0.25f;
	// Un archer s'écarte d'un fantassin ennemi qu'il voit à moins de X.
	UPROPERTY(EditAnywhere, Category = "Combat") float ArcherPersonalDanger = 1500.f;
	// Un archer ne s'écarte que si les fantassins ennemis proches sont plus de X fois plus nombreux que ses amis proches (lui compris).
	UPROPERTY(EditAnywhere, Category = "Combat") float ArcherStandOdds = 1.5f;
	// Même en grand surnombre, il tient son poste (tire, puis se bat) jusqu'à ce que l'ennemi soit à moins de X cm.
	UPROPERTY(EditAnywhere, Category = "Combat") float ArcherFleeDistance = 500.f;

	// ---------- Coups, armure et blessures (document « Équipement, armure et coups ») ----------
	// Un coup qui porte tire un score de blessure de 0 à 100, plus le bonus de l'attaquant (expérience × ExperienceAttackBonus).
	// À CriticalScore ou plus, c'est un critique (il a trouvé une faille) : on relance sans armure, et si la relance est encore
	// critique, on relance et on additionne (au plus MaxCriticalRolls relances). Sinon on retire l'armure de la zone
	// (plus bouclier ou pavois s'ils couvrent, plafonnée à 75) et le bonus du défenseur (expérience × ExperienceDefenseBonus).
	// Le score final se lit sur la graduation ci-dessous (effet selon la zone + PV perdus).

	// Où porte un coup au corps à corps : poids de base par zone (tête, torse, bras, jambes), tirés au hasard.
	UPROPERTY(EditAnywhere, Category = "Blessures") float HeadWeight = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float TorsoWeight = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ArmsWeight = 0.25f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float LegsWeight = 0.2f;
	// Visée : un combattant expérimenté vise la zone la moins armurée. Poids × (1 + expérience × X × faiblesse de la zone).
	UPROPERTY(EditAnywhere, Category = "Blessures") float AimWeakSpot = 3.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ExperienceAttackBonus = 20.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ExperienceDefenseBonus = 20.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float CriticalScore = 95.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") int32 MaxCriticalRolls = 3;
	// Graduation : seuils des paliers 2 à 6 (sous le premier : aucun effet), et PV perdus à chaque palier (1 à 6).
	UPROPERTY(EditAnywhere, Category = "Blessures") TArray<float> BandScores = { 15.f, 30.f, 50.f, 70.f, 85.f };
	UPROPERTY(EditAnywhere, Category = "Blessures") TArray<float> BandHitPoints = { 0.f, 5.f, 15.f, 30.f, 50.f, 80.f };
	// Tête : secoué / sonné / sonné longtemps (s), à terre (s) ; au dernier palier, chance de mourir sur le coup.
	UPROPERTY(EditAnywhere, Category = "Blessures") float ShakenTime = 1.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float StunTime = 3.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float HeavyStunTime = 6.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float KnockdownTime = 10.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float HeadDeathChance = 0.3f;
	// Torse : repoussé (s), souffle coupé (s, ne frappe plus).
	UPROPERTY(EditAnywhere, Category = "Blessures") float StaggerTime = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float WindedTime = 2.f;
	// Bras : garde baissée (s, défense × GuardDownDefense) ; engourdi (attaque et défense − ArmWeak pendant ArmWeakTime) ;
	// blessé (− ArmInjury jusqu'à la fin) ; au palier 5 il lâche son bouclier, ou son arme (il tire alors sa dague).
	UPROPERTY(EditAnywhere, Category = "Blessures") float GuardDownTime = 1.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float GuardDownDefense = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ArmWeak = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ArmWeakTime = 10.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float ArmInjury = 0.5f;
	// Jambes : trébuche (vitesse − StumbleSlow pendant StumbleTime), ralenti (− LegSlow pendant LegSlowTime),
	// boite (− LegInjury jusqu'à la fin) ; au palier 5 il tombe et se traîne (vitesse × CrawlSpeed, défense × CrawlDefense).
	UPROPERTY(EditAnywhere, Category = "Blessures") float StumbleSlow = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float StumbleTime = 2.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float LegSlow = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float LegSlowTime = 10.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float LegInjury = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float CrawlSpeed = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float CrawlDefense = 0.5f;
	// Bras blessé : un archer vise moins bien (cône × (1 + blessure × X)).
	UPROPERTY(EditAnywhere, Category = "Blessures") float ArmAimSpread = 2.f;
	// Sonné ou à terre : défense × X ; sonné : vitesse × Y.
	UPROPERTY(EditAnywhere, Category = "Blessures") float StunDefense = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float StunSpeed = 0.3f;
	// Saignement : palier 4 (plaie) et palier 5 (plaie grave), en PV par seconde.
	UPROPERTY(EditAnywhere, Category = "Blessures") float WoundBleed = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float SevereWoundBleed = 1.2f;
	// Sous X PV/s, la plaie se referme seule (le saignement baisse de MinorBleedRecovery par seconde).
	// Au-dessus, c'est grave : le soldat sort de la ligne (BandageDistance derrière sa troupe) et se bande BandageTime secondes.
	UPROPERTY(EditAnywhere, Category = "Blessures") float SevereBleed = 1.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float MinorBleedRecovery = 0.05f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float BandageDistance = 500.f;
	UPROPERTY(EditAnywhere, Category = "Blessures") float BandageTime = 12.f;
	// Hors de combat : un ennemi au contact qui n'a plus personne debout à frapper achève un soldat à terre à sa portée,
	// avec la chance X à chaque coup qu'il pourrait porter.
	UPROPERTY(EditAnywhere, Category = "Blessures") float FinishChance = 0.3f;

	// Armure abîmée : un petit bonus de chance pour l'attaquant, jamais une stratégie.
	// Chance = points arrêtés par l'armure × ArmorWearChance ; ÷ 2 si la zone est à HeavyArmor ou plus ; masse × MaceArmorWear.
	UPROPERTY(EditAnywhere, Category = "Armure") float ArmorWearChance = 0.001f;
	UPROPERTY(EditAnywhere, Category = "Armure") float HeavyArmor = 50.f;
	UPROPERTY(EditAnywhere, Category = "Armure") float MaceArmorWear = 2.f;
	// Sorte de dégât : permanent (chance X, −1 à −4 points), temporaire (chance Y, −TempArmorLoss jusqu'à réparation), sinon handicapant.
	UPROPERTY(EditAnywhere, Category = "Armure") float PermanentShare = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Armure") float TemporaryShare = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Armure") float TempArmorLoss = 20.f;
	// Réparer ou retirer une pièce : X secondes à l'écart de la mêlée (aucun ennemi à moins de RepairSafeDistance).
	// Pièce retirée : la zone garde RemovedArmorShare de son armure (ce qu'il y a dessous).
	UPROPERTY(EditAnywhere, Category = "Armure") float RepairTime = 10.f;
	UPROPERTY(EditAnywhere, Category = "Armure") float RepairSafeDistance = 800.f;
	UPROPERTY(EditAnywhere, Category = "Armure") float RemovedArmorShare = 0.25f;
	// Pièce faussée : tête, vision − X ; bras, frappe − Y ; jambes, vitesse − Z ; torse, vitesse − W (en attendant la fatigue).
	UPROPERTY(EditAnywhere, Category = "Armure") float HeadHandicapVision = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Armure") float ArmsHandicapAttack = 0.25f;
	UPROPERTY(EditAnywhere, Category = "Armure") float LegsHandicapSpeed = 0.2f;
	UPROPERTY(EditAnywhere, Category = "Armure") float TorsoHandicapSpeed = 0.1f;
	// Retirer une pièce gênante : chance à chaque réparation = X + expérience × Y (un vétéran juge mieux).
	UPROPERTY(EditAnywhere, Category = "Armure") float RemovePieceChance = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Armure") float RemovePieceExperience = 0.6f;
	// Casque fermé : tête à X ou plus, vision − Y.
	UPROPERTY(EditAnywhere, Category = "Armure") float ClosedHelmArmor = 50.f;
	UPROPERTY(EditAnywhere, Category = "Armure") float ClosedHelmVision = 0.2f;

	// ---------- Armes ----------
	// Épée : coups × X plus espacés (donc plus rapides) ; −Y au score des coups qu'elle pare de face.
	UPROPERTY(EditAnywhere, Category = "Armes") float SwordInterval = 0.8f;
	UPROPERTY(EditAnywhere, Category = "Armes") float SwordParry = 5.f;
	// Hache : PV perdus × X ; use les boucliers × Y.
	UPROPERTY(EditAnywhere, Category = "Armes") float AxeHitPoints = 1.25f;
	UPROPERTY(EditAnywhere, Category = "Armes") float AxeShieldWear = 2.f;
	// Trop près : sous la moitié de son allonge, une arme à deux mains, d'hast ou une lance frappe mal (attaque × X).
	UPROPERTY(EditAnywhere, Category = "Armes") float TooCloseAttack = 0.5f;
	// Un coup est « de face » s'il vient à moins de X degrés de là où regarde le défenseur (bouclier, parade de l'épée).
	UPROPERTY(EditAnywhere, Category = "Armes") float FrontAngle = 60.f;
	// Un bouclier perd X fois les points qu'il a arrêtés ; une flèche plantée dedans lui retire ArrowShieldWear.
	UPROPERTY(EditAnywhere, Category = "Armes") float ShieldWear = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Armes") float ArrowShieldWear = 2.f;
	// Pavois : temps pour le poser, le relever ou le reprendre (s). Il est posé à X cm devant le tireur.
	UPROPERTY(EditAnywhere, Category = "Armes") float PaviseHandleTime = 3.f;
	UPROPERTY(EditAnywhere, Category = "Armes") float PaviseOffset = 60.f;
	// Flèches : score = tirage 0-100 × min(énergie / X joules, ArrowMaxFactor).
	UPROPERTY(EditAnywhere, Category = "Armes") float ArrowReferenceEnergy = 90.f;
	UPROPERTY(EditAnywhere, Category = "Armes") float ArrowMaxFactor = 1.2f;
	// Flèches : la zone dépend de la hauteur d'impact (en part de la taille du soldat).
	// Au-dessus de HeadHeight : tête ; sous LegsHeight : jambes ; entre les deux : bras avec la chance ArrowArmsShare, sinon torse.
	UPROPERTY(EditAnywhere, Category = "Armes") float HeadHeight = 0.85f;
	UPROPERTY(EditAnywhere, Category = "Armes") float LegsHeight = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Armes") float ArrowArmsShare = 0.3f;

	// ---------- Projectiles ----------

	// Les flèches sont réelles : elles volent, retombent et ralentissent, et touchent ce qu'elles rencontrent.
	UPROPERTY(EditAnywhere, Category = "Projectiles") float Gravity = 980.f;			// cm/s²
	UPROPERTY(EditAnywhere, Category = "Projectiles") float AirDrag = 0.06f;			// part de la vitesse perdue par seconde
	// Cône de précision : écart type = AimSpread de la troupe × (1 + épuisement/100 × ExhaustedSpread) × (1 − expérience × Y) × (1 − posé × Z).
	UPROPERTY(EditAnywhere, Category = "Projectiles") float ExperienceSpread = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Projectiles") float SteadySpread = 0.4f;
	// L'archer tire s'il estime sa chance de toucher au-dessus de X ; sinon il se rapproche.
	UPROPERTY(EditAnywhere, Category = "Projectiles") float ShootThreshold = 0.3f;
	// Chaque flèche ratée d'affilée ajoute X au seuil : un archer posté qui rate tout finit par se rapprocher.
	UPROPERTY(EditAnywhere, Category = "Projectiles") float MissDoubt = 0.08f;
	// Cible qui bouge (il vise où elle est, sans anticiper) : son estimation de toucher est
	// ÷ (1 + (L / MoveErrorDistance)² + (R × RadialMoveWeight / MoveErrorDistance)²), avec L et R le déplacement de côté et
	// dans l'axe de tir pendant le vol. Au galop en travers sur 1,5 s de vol (13 m) : ÷ 5 ; un fantassin qui marche : à peine.
	// Plus de MaxLateralSpeed (cm/s) en travers : la cible ne l'intéresse presque plus (× FastTargetFactor).
	UPROPERTY(EditAnywhere, Category = "Projectiles") float MoveErrorDistance = 600.f;
	UPROPERTY(EditAnywhere, Category = "Projectiles") float RadialMoveWeight = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Projectiles") float MaxLateralSpeed = 400.f;
	UPROPERTY(EditAnywhere, Category = "Projectiles") float FastTargetFactor = 0.2f;
	// Il compare ses chances sur les X ennemis les plus proches qu'il voit (plus la cible de l'officier) et prend la meilleure.
	UPROPERTY(EditAnywhere, Category = "Projectiles") int32 ArcherCandidates = 6;
	// Choix de la cible que l'officier désigne : distance × (1 + vitesse de la cible / X) (cible lente d'abord).
	UPROPERTY(EditAnywhere, Category = "Projectiles") float FastTargetSpeed = 300.f;
	// Déviation de loin : le cône est × (1 + X × (distance / portée)²). À X = 2 : ×1,5 à mi-portée, ×3 à portée maximale.
	UPROPERTY(EditAnywhere, Category = "Projectiles") float LongRangeSpread = 2.f;
	// Les flèches plantées restent visibles X secondes. Elles ne gênent jamais les déplacements.
	UPROPERTY(EditAnywhere, Category = "Projectiles") float PlantedLifetime = 8.f;

	// Le tir se fait entièrement à l'arrêt : l'archer ne tire jamais en marchant. Arrêté, il lui faut ShootSettleTime
	// secondes pour se poser avant sa première flèche, et il ne recharge que s'il reste immobile.
	UPROPERTY(EditAnywhere, Category = "Combat") float ShootSettleTime = 1.5f;
	// Bonus d'immobilité (cône resserré de SteadySpread, rechargement × (1 − SteadyReloadBonus)) : nul pour la
	// 1re flèche, il monte avec chaque flèche tirée sans bouger et il est complet à la SteadyFullShot-ième.
	// Tout pas le remet à zéro.
	UPROPERTY(EditAnywhere, Category = "Combat") int32 SteadyFullShot = 3;
	UPROPERTY(EditAnywhere, Category = "Combat") float SteadyReloadBonus = 0.35f;
	// Un archer évite de viser un ennemi qui a un de ses camarades à moins de X (les flèches touchent aussi les amis).
	UPROPERTY(EditAnywhere, Category = "Combat") float FriendlyFireClearance = 300.f;

	// ---------- Boucliers ----------

	// Un soldat à bouclier le lève pendant X secondes après que des flèches sont tombées près de lui
	// (ou quand il entend « Boucliers ! »). Il ne le lève pas en mêlée ni en courant.
	UPROPERTY(EditAnywhere, Category = "Boucliers") float ShieldAlertTime = 4.f;
	// Le bouclier est un objet réel : baissé, il couvre le torse face à l'avant ; levé, il est incliné au-dessus
	// de la tête et arrête les flèches qui tombent, mais plus celles tirées à plat.
	// Bouclier levé, au corps à corps : défense × X.
	UPROPERTY(EditAnywhere, Category = "Boucliers") float ShieldUpMeleeDefense = 0.7f;
	// Bouclier levé : vitesse × X.
	UPROPERTY(EditAnywhere, Category = "Boucliers") float ShieldUpSpeed = 0.6f;
	// Bouclier levé : la vision se resserre comme si l'épuisement était plus haut de X × 100.
	UPROPERTY(EditAnywhere, Category = "Boucliers") float ShieldUpVision = 0.4f;

	// ---------- Charge ----------

	// L'officier crie « Chargez ! » si l'ennemi est à moins de ChargeDistance (et voir ChargeExhaustion).
	// Celui qui charge se défend mal : défense × X (il frappe en revanche avec le bonus de charge de sa troupe).
	UPROPERTY(EditAnywhere, Category = "Charge") float ChargeDefense = 0.6f;
	// Face à une charge, chacun réagit selon son épuisement : sous CounterChargeExhaustion il contre-charge,
	// sous FallBackExhaustion il tient la ligne, au-dessus il recule.
	// Tenir la ligne de pied ferme face à un chargeur : défense × X.
	UPROPERTY(EditAnywhere, Category = "Charge") float BracedDefense = 1.3f;
	// Un soldat en bout de ligne (au-delà de X × la demi-largeur de sa troupe) plie pour prendre le chargeur de flanc,
	// s'il a la place (aucun ennemi à moins de LocalRadius de lui ni de l'endroit où il va).
	UPROPERTY(EditAnywhere, Category = "Charge") float WingFraction = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Charge") float FlankOffset = 300.f;
	UPROPERTY(EditAnywhere, Category = "Charge") float LocalRadius = 400.f;

	// ---------- Lanciers ----------

	// Il garde l'ennemi à X × l'allonge de sa lance : il s'arrête là au lieu de coller, et recule d'un pas s'il a la place.
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearKeepDistance = 0.85f;
	// L'ennemi sous sa pointe (moins de la moitié de l'allonge) depuis X secondes : il lâche la lance pour son arme secondaire.
	// Un expérimenté la sort plus tôt : délai × (1 − expérience × SidearmExperience).
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SidearmDelay = 2.5f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SidearmExperience = 0.7f;
	// Déployés à moins de X d'une troupe d'archers alliée : ils la protègent (sinon : comme des hommes d'armes).
	UPROPERTY(EditAnywhere, Category = "Lanciers") float ArcherGuardDistance = 1500.f;
	// Ils se tiennent à X devant les archers, du côté de la menace. Dans un rayon GuardLeash autour de cette place, ils vont
	// repousser l'infanterie et les cavaliers qui foncent vers leurs archers, puis reviennent ; ils ne poursuivent pas au-delà.
	UPROPERTY(EditAnywhere, Category = "Lanciers") float GuardOffset = 600.f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float GuardLeash = 2500.f;
	// La menace qui oriente les gardes : un cavalier compte comme s'il était X fois plus près (ils se placent d'abord
	// face à la cavalerie), et la direction des gardes suit un cavalier à la vitesse GuardTurnRider (0,1 sinon).
	UPROPERTY(EditAnywhere, Category = "Lanciers") float GuardRiderPriority = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float GuardTurnRider = 0.3f;
	// L'officier fait coucher les lances devant une masse de cavaliers (TightenRiders à moins de TightenRadius)
	// ou de l'infanterie à moins de ChargeDistance.
	// Menace d'une seule direction : « Piques en ligne ! », toutes les lances vers elle. Menaces écartées de plus de
	// SquareAngle degrés de leur direction moyenne (flanc, dos, plusieurs côtés) : « Formez le carré ! ».
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SquareAngle = 70.f;
	// Carré autour d'archers : marge (cm) entre les archers et les piquiers du côté.
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SquareArcherMargin = 250.f;
	// Lance couchée : vitesse × SpearLoweredSpeed, vitesse de rotation × SpearLoweredTurn ; il marche encore moins vite
	// s'il doit aller de côté. Sans ordre, il la couche quand un ennemi est à moins de SpearLowerDistance (un cavalier :
	// seulement s'il vient vers lui).
	// Coucher ou relever la lance prend SpearSwitchTime secondes (il ne frappe pas pendant ce temps).
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearLoweredSpeed = 0.45f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearLoweredTurn = 0.25f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearLowerDistance = 1000.f;
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearSwitchTime = 0.8f;
	// Sans ordre, un lancier plante sa lance face à un cavalier qu'il voit arriver au galop à moins de X.
	UPROPERTY(EditAnywhere, Category = "Lanciers") float SpearBraceDistance = 2000.f;

	// ---------- Cavalerie ----------

	// Il charge (au galop, bonus de charge) quand sa cible est à moins de X.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float CavalryChargeDistance = 2500.f;
	// Refus : à moins de RefuseCheckDistance de sa cible, il compte les lances couchées tournées vers lui à moins de
	// RefuseRadius de son trajet. À RefuseSpears ou plus, il se dérobe et laisse cette troupe RefuseTime secondes.
	// Lances levées, ou de flanc ou de dos : elles ne comptent pas.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float RefuseCheckDistance = 1500.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float RefuseRadius = 400.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") int32 RefuseSpears = 3;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float RefuseTime = 10.f;
	// Il se faufile entre les lanciers en gardant une distance de sécurité, même au galop : X devant une lance couchée
	// tournée vers lui, SpearSafeDistance d'un lancier qui ne le menace pas (lance levée, ou vu de flanc ou de dos).
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float SpearAvoidDistance = 600.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float SpearSafeDistance = 400.f;
	// Contre une troupe qui tient : après le choc il dégage à X de la mêlée, pendant au moins DisengageTime, puis recharge.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float DisengageDistance = 3000.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float DisengageTime = 6.f;
	// En dégageant, il part en biais de X degrés du côté où il galope déjà, pour tourner en arc plutôt que faire demi-tour.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float DisengageBend = 60.f;
	// Rayon de virage d'un cheval au galop (plus petit au pas) : il tourne en arc au lieu de pivoter sur place.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float HorseTurnRadius = 1000.f;
	// Au moins X fantassins frais qui lui font face et marchent sur lui à moins de CavalryFootThreatRadius : il dégage avant le choc.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") int32 CavalryFootThreatCount = 4;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float CavalryFootThreatRadius = 1500.f;
	// Choix de la cible : distance × X (plus petit = préféré). Archers d'abord, puis fuyards, puis troupes vulnérables
	// (épuisement au-dessus de FallBackExhaustion, occupées en mêlée, isolées, ou prises de flanc), lanciers en dernier.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float PreferRanged = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float PreferFleeing = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float PreferVulnerable = 0.7f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float PreferSpearmen = 3.f;
	// Archers ennemis : il compare la menace ennemie (ThreatAt) à la cible et sur son trajet avec la force de sa troupe
	// autour de lui. Il fonce si menace <= force × CavalryAttackRatio ; sinon il tourne autour de la cible à
	// CavalryOrbitRadius, en avançant de CavalryOrbitStep degrés à la fois, jusqu'à trouver une brèche.
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float CavalryAttackRatio = 1.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float CavalryOrbitRadius = 2000.f;
	UPROPERTY(EditAnywhere, Category = "Cavalerie") float CavalryOrbitStep = 35.f;

	// ---------- Menace ----------

	// Cercles de menace (ThreatAt) : chaque soldat actif projette un poids selon son arme, sur un rayon
	// = rayon de base + allonge + distance qu'il parcourt en ThreatReactTime secondes ; la menace décroît avec la distance
	// et celles des alliés s'additionnent. Lance couchée : forte et large vers l'avant (× ThreatSpearBack sur les côtés et
	// derrière), mais lente. Lance levée : ThreatSpearRaised. Fantassin d'arme courte : ThreatFoot. Archer : faible.
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatReactTime = 2.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatSpearLowered = 3.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatSpearRadius = 600.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatSpearBack = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatSpearRaised = 1.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatFoot = 1.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatFootRadius = 300.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatArcher = 0.2f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatArcherRadius = 200.f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatRider = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Menace") float ThreatRiderRadius = 300.f;

	// ---------- Chaleur (carte de menace) ----------

	// Chaque soldat actif « chauffe » le sol autour de lui (mêmes poids et rayons que la Menace) : fort devant lui,
	// faible sur les côtés et dans le dos (HeatBack = part gardée derrière). Les archers sont froids (ThreatArcher faible).
	// Lance couchée : juste devant la pointe (moins de HeatSpearBlindDist) c'est froid (× HeatSpearBlindFactor),
	// puis très chaud sur toute la longueur de la lance. Les soldats qui avancent sans ennemi au contact descendent
	// vers le plus froid : ils contournent les murs de lances par les flancs et le dos, et évitent les mauvais sols.
	UPROPERTY(EditAnywhere, Category = "Chaleur") bool bUseHeat = true;
	// Taille d'une case de la carte (cm). 400 = 4 m. Plus petit = plus précis mais bien plus coûteux (diviser par 2 coûte 4 fois plus).
	// Les blobs de l'officier font 4 cases de côté.
	UPROPERTY(EditAnywhere, Category = "Chaleur", meta = (ClampMin = "100", ClampMax = "1600")) float HeatCellSizeCm = 400.f;
	// Brouillard de guerre sur les blobs de l'officier : seules les troupes ennemies vues par un des siens (depuis moins de FogMemory secondes) y comptent.
	UPROPERTY(EditAnywhere, Category = "Chaleur") bool bFogOfWar = true;
	UPROPERTY(EditAnywhere, Category = "Chaleur", meta = (ClampMin = "0", ClampMax = "60")) float FogMemory = 8.f;
	// La carte est recalculée tous les X pas de simulation.
	UPROPERTY(EditAnywhere, Category = "Chaleur", meta = (ClampMin = "1")) int32 HeatRefreshSteps = 2;
	UPROPERTY(EditAnywhere, Category = "Chaleur", meta = (ClampMin = "0", ClampMax = "1")) float HeatBack = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatSpearBlindDist = 120.f;
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatSpearBlindFactor = 0.2f;
	// Jusqu'où un soldat regarde devant lui pour choisir son chemin (cm).
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatLookahead = 2500.f;
	// En deçà, il connaît vraiment ce qui l'entoure (carte fine). Au-delà, seule l'information approximative de son officier
	// (blobs de 16 m) lui parvient, et seulement s'il entend son officier ; sinon il ne sait rien.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatLocalRadius = 1200.f;
	// Détour (cm) qu'un soldat accepte pour éviter une unité de chaleur. Plus haut = plus prudent, plus de contournements.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatAversion = 400.f;
	// Même chose pour un sol lent (boue, forêt, pente) : part de la distance perdue par unité de lenteur.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float TerrainAversion = 0.8f;
	// Rapport de forces (chaleur alliée / chaleur ennemie autour de lui et du point d'impact). Une charge (ordonnée, contre-charge,
	// cavalerie) n'a lieu que s'il atteint ChargeMinBalance ; sinon on tient, ou le cavalier se dérobe. La peur (danger vu)
	// est multipliée par 1 / rapport, bornée entre HeatFearMin (dominant : il tient devant un seul homme) et HeatFearMax (dominé).
	UPROPERTY(EditAnywhere, Category = "Chaleur") float ChargeMinBalance = 1.f;
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatFearMin = 0.3f;
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatFearMax = 1.5f;
	// Cavalerie : une cible sur un sol lent paraît plus loin de (1 + ça × lenteur du sol). 0 = ignoré.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float CavalryTerrainPenalty = 0.5f;
	// « Chargez ! » entendu : la prudence est multipliée par ça.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatChargeFactor = 0.2f;
	// Bonus (cm) pour aller tout droit : évite de zigzaguer pour rien.
	UPROPERTY(EditAnywhere, Category = "Chaleur") float HeatStraightBonus = 100.f;

	// ---------- Chaleur par type de troupe ----------

	// Chaque type lit la même carte de chaleur et de terrain à sa façon : des coefficients par type
	// (« Pied » = hommes d'armes et lanciers, « Tireur » = archers et arbalétriers, « Cavalier »).
	// Danger : multiplie la prudence face à la chaleur ennemie (et aux flèches tombées).
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float DangerMulFoot = 1.f;
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float DangerMulRanged = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float DangerMulRider = 1.2f;
	// Sol lent (boue, forêt, pente) : multiplie TerrainAversion.
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float TerrainMulFoot = 1.f;
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float TerrainMulRanged = 1.f;
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float TerrainMulRider = 1.5f;
	// Distance (cm) de la cible en deçà de laquelle le terrain bloquant ne retient plus la cavalerie (voir la table de couches).
	// Les autres interactions (flèches, morts, fuites, couvert, goulots, hauteur, zones peintes) sont dans la table
	// de couches, ABInfluence::Weights (ABBattleInfluence.cpp) : une ligne par interaction.
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float TargetNearDist = 3000.f;
	// Contrôle (force alliée - ennemie) et vulnérabilité (tension forte, contrôle faible) : recalculés tous les X rafraîchissements de la chaleur.
	UPROPERTY(EditAnywhere, Category = "Chaleur par type", meta = (ClampMin = "1")) int32 ControlRefreshSteps = 3;
	// Chaleur (de la plus faible des deux armées) à partir de laquelle la tension vaut 0,5.
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") float TensionRef = 1.f;
	// La box de la troupe s'oriente vers là où son officier veut aller (sinon vers l'ennemi le plus proche).
	UPROPERTY(EditAnywhere, Category = "Chaleur par type") bool bFrameFollowsOfficerGoal = true;

	// ---------- Effectifs ----------

	// Soldats ajoutés (ou retirés si négatif) à chaque troupe, en plus de son effectif de base, à pied et à cheval.
	// Pris en compte au prochain déploiement (R ou N), pas en pleine bataille.
	UPROPERTY(EditAnywhere, Category = "Effectifs", meta = (ClampMin = "-9", ClampMax = "90")) int32 ExtraFootSoldiers = 10;
	UPROPERTY(EditAnywhere, Category = "Effectifs", meta = (ClampMin = "-9", ClampMax = "90")) int32 ExtraMountedSoldiers = 0;

	// ---------- Cohésion ----------

// Chaque troupe a une enveloppe souple centrée sur son officier et tournée vers l'ennemi : un coin pour la cavalerie qui	// avance ou charge, un carré (« Formez le carré ! ») ou une ligne pour l'infanterie ; elle rétrécit avec les pertes.	// Il n'y a pas de place assignée : dans l'enveloppe, et à moins de FormationRadius de son bord, le soldat est libre.	// Plus loin, quand il se déplace sans contact, il est attiré vers elle, d'autant plus que sa cohésion est forte.	// La cohésion baisse avec la fatigue, le danger, le combat (FormationFightFactor) et les sols lents.
	UPROPERTY(EditAnywhere, Category = "Cohésion") bool bUseCohesion = true;
	UPROPERTY(EditAnywhere, Category = "Cohésion") float FormationRadius = 800.f;
	// Poids de la place dans le choix du chemin (1 = autant que le but ; plus = plus fort).
	UPROPERTY(EditAnywhere, Category = "Cohésion") float FormationPull = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Cohésion", meta = (ClampMin = "0", ClampMax = "1")) float FormationFatigue = 0.8f;
	UPROPERTY(EditAnywhere, Category = "Cohésion", meta = (ClampMin = "0", ClampMax = "1")) float FormationFightFactor = 0.3f;
	// Rappel vers la box pendant un engagement ou un combat (0 = aucun, c'est le réglage par défaut ; essaie 0,5). Il s'ajoute au but
	// du soldat, donc trop fort il l'empêche d'aller au contact.
	UPROPERTY(EditAnywhere, Category = "Cohésion", meta = (ClampMin = "0", ClampMax = "3")) float FormationCombatPull = 0.6f;
	// Les cavaliers sont rappelés vers leur box X fois plus fort que l'infanterie (ils s'étirent vite en galopant).
	UPROPERTY(EditAnywhere, Category = "Cohésion", meta = (ClampMin = "1", ClampMax = "5")) float MountedFormationFactor = 2.5f;
	// Part du rappel qui reste pendant une charge lancée (0 = la charge s'en libère, 1 = rappel plein).
	UPROPERTY(EditAnywhere, Category = "Cohésion", meta = (ClampMin = "0", ClampMax = "1")) float FormationChargeFactor = 0.6f;
	// Écart entre soldats dans la forme, par rapport à l'écart de la troupe.
	UPROPERTY(EditAnywhere, Category = "Cohésion") float FormationSpacing = 1.2f;
	// Vitesse à laquelle le cadre se tourne vers l'ennemi (part de l'écart rattrapée à chaque pas).
	UPROPERTY(EditAnywhere, Category = "Cohésion") float FrameTurn = 0.1f;

	// ---------- Abri ----------

	// Un soldat sans bouclier sous les flèches va se mettre derrière l'allié à bouclier le plus proche (à moins de
	// CoverSearchDistance), à CoverOffset de lui, du côté opposé aux tireurs ; seulement si cet abri reste à moins de
	// CoverLeash du centre de sa troupe.
	UPROPERTY(EditAnywhere, Category = "Abri") float CoverSearchDistance = 1500.f;
	UPROPERTY(EditAnywhere, Category = "Abri") float CoverOffset = 200.f;
	UPROPERTY(EditAnywhere, Category = "Abri") float CoverLeash = 1500.f;

	// ---------- Optimisation : troupes loin du combat ----------

	// Aucun ennemi debout à moins de NeutralRadius d'aucun de ses hommes (ou de sa portée de tir, si elle est plus
	// grande), et pas de flèches autour : la troupe passe en état neutre. Seul son officier réfléchit, toutes les
	// NeutralThinkInterval secondes, et la troupe marche en bloc vers le but qu'il choisit. Chacun reprend sa propre
	// logique dès qu'un ennemi entre dans ce rayon. Le comportement au contact ne change pas.
	UPROPERTY(EditAnywhere, Category = "Optimisation") bool bUseNeutralState = true;
	UPROPERTY(EditAnywhere, Category = "Optimisation") float NeutralRadius = 15000.f;
	UPROPERTY(EditAnywhere, Category = "Optimisation") float NeutralThinkInterval = 2.f;
	// Vrai : au calme, un soldat voit à la portée de sa troupe (VisionRange, 20 à 40 m) ; l'officier garde CalmRange.
	// Faux : tout le monde voit à CalmRange (ancien réglage, bien plus coûteux sur une grosse armée).
	UPROPERTY(EditAnywhere, Category = "Optimisation") bool bTroopVisionRange = true;

	// ---------- Commandement : l'officier voit pour sa troupe ----------

	// Un soldat voit court (VisionRange de sa troupe) ; l'officier garde la vue large. Un soldat qui voit l'ennemi crie :
	// ses camarades à moins de CryRadius se tournent vers lui (AlertDuration secondes), sans rien calculer de plus.
	UPROPERTY(EditAnywhere, Category = "Commandement") float CryRadius = 1500.f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float CryInterval = 1.f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float AlertDuration = 4.f;
	// Archers : l'officier désigne une zone de tir (rayon, durée) où ils voient aussi loin que nécessaire.
	UPROPERTY(EditAnywhere, Category = "Commandement") float ArcherZoneRadius = 2500.f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float ArcherZoneHold = 3.f;
	// L'officier revoit l'objectif de sa troupe (la troupe ennemie à rejoindre) toutes les ObjectiveInterval secondes.
	UPROPERTY(EditAnywhere, Category = "Commandement") float ObjectiveInterval = 2.f;
	// Officier tombé : la troupe est confuse de ConfusionMax (recrues) à ConfusionMin (vétérans) secondes, allongées
	// par l'épuisement moyen (× 1 + épuisement/100 × ConfusionExhaustion), puis le plus expérimenté prend le relais.
	// Hors combat, elle se regroupe en attendant vers la zone la plus sûre de la carte de chaleur.
	UPROPERTY(EditAnywhere, Category = "Commandement") float ConfusionMin = 3.f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float ConfusionMax = 12.f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float ConfusionExhaustion = 0.5f;
	UPROPERTY(EditAnywhere, Category = "Commandement") float SafeInterval = 2.f;

	// ---------- Tir : correction par troupe ----------

	// Le premier tir vise avec la table d'angles ; ensuite la troupe corrige d'après où retombent ses flèches : une flèche
	// qui retombe à plus de AimTolerance de la cible est « ratée » et la troupe en corrige AimGain de l'erreur (portée et
	// direction, plafonnées). La correction s'estompe de AimBiasDecay par seconde. HitRate est la part de flèches réussies
	// (moyenne glissante de lissage HitRateSmoothing) : sous le seuil de tir, les archers se rapprochent.
	UPROPERTY(EditAnywhere, Category = "Tir") float AimTolerance = 500.f;
	UPROPERTY(EditAnywhere, Category = "Tir") float AimGain = 0.4f;
	UPROPERTY(EditAnywhere, Category = "Tir") float AimBiasDecay = 0.1f;
	UPROPERTY(EditAnywhere, Category = "Tir") float HitRateSmoothing = 0.15f;
	UPROPERTY(EditAnywhere, Category = "Tir") float MaxRangeBias = 3000.f;
	UPROPERTY(EditAnywhere, Category = "Tir") float MaxYawBias = 8.f;
};
