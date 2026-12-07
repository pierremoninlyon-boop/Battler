#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/ABSquadState.h"
#include "Simulation/ABInfluence.h"
#include "Simulation/ABSoldierState.h"
#include "Simulation/ABProjectile.h"
#include "ABBattleSubsystem.generated.h"

class UABArmyPreset;
class UABBehaviorTuning;
class AABDeploymentZone;
class AABBattleRenderer;
class UABTerrainSubsystem;

// Un coup qui porte (arme ou flèche), avant l'armure. Voir ApplyDamage.
struct FABHit
{
	float RollScale = 1.f;		// le tirage 0-100 est multiplié par ça (flèche : selon son énergie)
	float AttackBonus = 0.f;	// ajouté au tirage (expérience de l'attaquant)
	EABBodyZone Zone = EABBodyZone::Torso;
	EABWeaponHead Head = EABWeaponHead::Plain;
	FVector2D From = FVector2D::ZeroVector;	// d'où vient le coup (bouclier de face, pavois dans le dos)
	bool bUnseen = false;		// la victime ne l'a pas vu venir
	bool bArrow = false;		// projectile : le bouclier l'a déjà arrêté physiquement s'il était sur le trajet
	bool bParryable = false;	// coup de mêlée : une épée peut le parer de face
};

// Liste d'Id de soldats rendue par la grille spatiale (sans allocation tant qu'elle reste petite).
using FABNearList = TArray<int32, TInlineAllocator<64>>;

// Le cône de vision d'un soldat à un instant donné (voir GetVision) : calculé une fois avant une boucle.
struct FABSight
{
	float Range = 0.f;
	float Focus = 0.f;
	float Periphery = 0.f;
	// Archers : zone de tir désignée par l'officier, où il voit sans tenir compte du cône ni de la portée.
	FVector2D ZoneCenter = FVector2D::ZeroVector;
	float ZoneRadius = 0.f;
};

DECLARE_MULTICAST_DELEGATE(FABOnBattleReset);
// Une flèche s'est plantée. VictimId = le soldat touché (INDEX_NONE : sol ou bouclier). bWounded : il est blessé.
DECLARE_MULTICAST_DELEGATE_ThreeParams(FABOnArrow, int32 /*ShooterId*/, int32 /*VictimId*/, bool /*bWounded*/);
// Fin de bataille. Vainqueur = 0 ou 1, ou INDEX_NONE si les deux camps sont défaits en même temps.
DECLARE_MULTICAST_DELEGATE_OneParam(FABOnBattleEnded, int32 /*WinnerTeam*/);

// La simulation de bataille, au niveau du soldat. Un seul par monde, créé automatiquement
// (équivalent Unity : un manager singleton, sans avoir à le poser dans la scène).
//
// Chaque soldat perçoit (vision qui se resserre avec l'épuisement), décide selon son rôle
// (son arme + sa place dans la troupe), se déplace, combat. L'officier voit plus large
// et crie des ordres à ceux qui peuvent encore l'entendre.
// La simulation ne touche jamais aux acteurs visuels : ils lisent l'état et écoutent les événements.
UCLASS()
class AUTOBATTLER_API UABBattleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// Altitude du sol (cm) sous un point : 0 sur un sol plat. Les hauteurs de la simulation (flèches, boucliers) sont
	// des altitudes absolues dans ce repère ; un soldat se tient à GetGroundHeight de sa position.
	float GetGroundHeight(const FVector2D& P) const;

	// --- Mise en place ---
	void ClearBattle();
	int32 DeployArmy(const UABArmyPreset* Army, int32 Team, const AABDeploymentZone* Zone);
	void SetTuning(const UABBehaviorTuning* InTuning);
	void StartBattle(int32 Seed);

	// --- Lecture ---
	const TArray<FABSquadState>& GetSquads() const { return Squads; }
	const TArray<FABSoldier>& GetSoldiers() const { return Soldiers; }
	const TArray<FABProjectile>& GetProjectiles() const { return Projectiles; }
	const TArray<FABPavise>& GetPavises() const { return Pavises; }
	const FABSquadState* FindSquad(int32 Id) const { return Squads.IsValidIndex(Id) ? &Squads[Id] : nullptr; }
	const FABSoldier* FindSoldier(int32 Id) const { return Soldiers.IsValidIndex(Id) ? &Soldiers[Id] : nullptr; }
	const UABBehaviorTuning* GetTuning() const { return Tuning; }
	// Peindre à la main une couche (ordres du joueur : Objective, HoldZone, AvoidZone) ; Amount négatif efface.
	void PaintLayer(EABLayer Layer, int32 Team, const FVector2D& Center, float Radius, float Amount);
	// Copie de travail des réglages, modifiable pendant la partie (menu M) sans toucher au Data Asset. Elle survit aux relances.
	UABBehaviorTuning* GetEditableTuning();
	// Retour aux valeurs du Data Asset (ou aux valeurs par défaut).
	void ResetTuning();
	// Les valeurs de départ : le Data Asset, ou les valeurs par défaut.
	const UABBehaviorTuning* GetSourceTuning() const;
	bool IsBattleRunning() const { return bRunning; }
	bool IsBattleOver() const { return bOver; }
	int32 GetWinner() const { return Winner; }
	float GetBattleTime() const { return BattleTime; }
	// Avancement entre deux pas de simulation (0 à 1), pour lisser l'affichage.
	float GetStepAlpha() const { return Accumulator / StepSeconds; }

	// Ce que le soldat voit : portée et demi-angles de son cône, selon son épuisement.
	void GetVision(const FABSoldier& S, float& OutRange, float& OutFocusHalfAngle, float& OutPeripheryHalfAngle) const;
	// bWithSense : compter aussi ce qui est senti tout près, même dans le dos.
	bool CanSee(const FABSoldier& S, const FVector2D& Point, bool bWithSense = true) const;
	// Même chose avec un cône déjà calculé (SightOf) : bien plus rapide dans une boucle sur beaucoup de soldats.
	bool CanSee(const FABSoldier& S, const FABSight& Sight, const FVector2D& Point, bool bWithSense = true, bool bLineOfSight = true) const;
	FABSight SightOf(const FABSoldier& S) const;

	// Débogage : 0 = rien, 1 = cônes de vision des officiers, 2 = de tous les soldats.
	int32 DebugVisionLevel = 0;
	// Débogage : 0 = rien, 1 = chaleur du camp 0, 2 = du camp 1, 3 = les deux, 4 = blobs de l'officier, 5 = enveloppes de formation, 6 = vue globale (danger + terrain + couches) selon DebugViewClass.
	int32 DebugHeatLevel = 0;
	// Vue globale (niveau 6 de H) : de quel type de soldat on voit la carte (touche J) : 0-2 = camp 0 fantassin/archer/cavalier, 3-5 = camp 1.
	int32 DebugViewClass = 0;
	// Brouillard de guerre à l'écran (touche F) : 0 = tout révélé, 1 = vision du camp 0 (par défaut), 2 = camp 1, 3 = les deux réunis.
	int32 DebugFogMode = 1;
	// Débogage : contour de l'enveloppe de chaque troupe (touche G).
	bool DebugFormations = false;

	// --- Test de charge ---
	// Afficher en haut de l'écran le nombre de soldats et les temps de calcul.
	bool bShowStats = true;
	// Temps de calcul moyen d'un pas de simulation (ms). Il doit rester sous 100 ms (un pas = 0,1 s de bataille).
	float GetStepMs() const { return StepMs; }
	// Vitesse réelle de la bataille par rapport à celle demandée (1 = elle suit ; 0,5 = elle tourne au ralenti).
	float GetRealtimeRatio() const { return RealtimeRatio; }
	// Détail du temps d'un pas (ms) : 0 vue, 1 déplacements, 2 combat et tir, 3 flèches, 4 le reste, 5 décisions, 6 ordres des officiers.
	static constexpr int32 PhaseCount = 11;
	float GetPhaseMs(int32 Phase) const { return PhaseMs[Phase]; }
	float GetHeatSubMs(int32 Index) const { return HeatSubMs[Index]; }
	float GetDecideSubMs(int32 Index) const { return DecideSubMs[Index]; }
	float GetArcherSubMs(int32 Index) const { return ArcherSubMs[Index]; }
	// Empreinte de l'état de la bataille : deux batailles identiques ont la même (sert à vérifier la grille, et plus tard le replay).
	uint32 ComputeFingerprint() const;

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
	// Où marcher quand on n'a rien au contact : l'ennemi à pied le plus proche qu'il voit, sinon le centre de la troupe
	// ennemie à pied la plus proche, sinon n'importe quelle troupe ennemie, sinon la zone ennemie. Personne n'attend sur place.
	FVector2D ViableGoal(const FABSoldier& S) const;
	void DecideArcher(FABSoldier& S, const FABSquadState& Squad);
	// Cavalier : chasse les archers et les fuyards, charge, dégage et recharge contre une troupe qui tient,
	// s'écarte des lances tournées vers lui et refuse le contact face à assez de lances plantées.
	void DecideCavalry(FABSoldier& S, const FABSquadState& Squad);
	// Lancier : l'ennemi a passé sa pointe trop longtemps, il lâche la lance pour son arme secondaire.
	void DrawSidearm(FABSoldier& S);
	void SetSpearLowered(FABSoldier& S, bool bLowered) const;	// couche ou relève la lance (prend SpearSwitchTime)
	// Lances plantées (lancier à pied, de pied ferme, lance en main) tournées vers Rider à moins de Radius de Point.
	int32 CountPlantedSpears(const FABSoldier& Rider, const FVector2D& Point, float Radius) const;
	// Cercles de menace : la somme des menaces que les soldats actifs du camp Team font peser sur Point
	// (arme, état, distance, vitesse d'intervention ; voir la catégorie « Menace » des réglages).
	float ThreatAt(const FVector2D& Point, int32 Team) const;
	// --- Chaleur ---
	// Carte de chaleur : pour chaque camp, la menace que ses soldats font peser sur chaque case de 4 m (devant eux surtout,
	// peu sur les côtés et derrière ; lance couchée : froid juste devant la pointe). Recalculée tous les HeatRefreshSteps pas.
	// Une seconde carte à 16 m (« blobs ») sert à l'officier, qui ne perçoit le lointain que de façon approximative.
	void BuildHeat();
	// Chaleur posée par le camp HeatTeam sur le point P : carte fine, ou blobs.
	float HeatAt(const FVector2D& P, int32 HeatTeam) const;
	float BlobHeatAt(const FVector2D& P, int32 HeatTeam) const;
	// Rapport de forces autour de lui et de Point : chaleur alliée / chaleur ennemie (1 = équilibre, 3 = il domine, 0,3 = dominé).
	float HeatBalance(const FABSoldier& S, const FVector2D& Point) const;
	// Une charge sur Point vaut-elle la peine ? Faux : elle serait suicidaire (la chaleur ennemie y domine trop).
	bool ChargeIsWorth(const FABSoldier& S, const FVector2D& Point) const;
	// Lenteur du sol en P pour avancer dans Dir (0 = pleine vitesse, 1 = moitié moins vite...).
	float TerrainSlowness(const FVector2D& P, const FVector2D& Dir, bool bMounted) const;
	// Où marcher pour rejoindre Goal en descendant vers le plus froid : renvoie Goal si tout droit est le mieux.
	FVector2D SteerAround(const FABSoldier& S, const FVector2D& Goal) const;
	void DrawHeatDebug() const;
	// ---- Couches d'influence (voir ABInfluence.h et ABBattleInfluence.cpp) ----
	void InitInfluence();
	void DecayInfluence(float Dt);
	void RecountShieldBearers();
	// Un événement pose sa quantité sur les couches que les règles désignent. Acteur = camp de celui qui agit.
	void Stamp(EABInfluenceEvent Event, const FVector2D& P, int32 ActorTeam);
	float LayerAt(EABLayer Layer, int32 Team, const FVector2D& P) const;
	// Contrôle et vulnérabilité, déduits de la chaleur.
	void UpdateControlLayers();
	// Requête générique : la meilleure case à Radius au plus autour du soldat selon sa table de poids.
	FVector2D BestCellAround(const FABSoldier& S, float Radius, float& OutScore) const;
	EABMoverClass MoverClassOf(const FABSoldier& S) const;
	// Valeurs des couches de déclenchement sur la case du soldat, calculées une fois par décision.
	void ComputeGates(const FABSoldier& S, FABInfluenceGates& Out) const;
	// Somme pondérée des couches en P, pour son type : positif = attrait, négatif = répulsion (fraction de la distance de regard).
	float LayerScore(const FABSoldier& S, EABMoverClass Class, const FVector2D& P, const FABInfluenceGates& Gates, bool bTargetNear) const;

	// --- Cohésion ---
	// Recalcule le cadre, la forme et les places de chaque troupe, puis sa cohésion (voir la catégorie « Cohésion »).
	void UpdateFormations();
	// Distance (cm) au contour de l'enveloppe de la troupe, négative dedans ; OutNearest = le point du contour le plus proche.
	float EnvelopeDistance(const FABSquadState& Q, const FVector2D& P, FVector2D& OutNearest) const;
	// Combien P dépasse le bord flou de l'enveloppe de la troupe du soldat (0 = dans l'enveloppe ou à moins de FormationRadius du bord).
	float EnvelopeExcess(const FABSoldier& S, const FVector2D& P, FVector2D& OutNearest) const;
	// À quel point il suit sa troupe en ce moment, de 0 (livré à lui-même) à 1 : fatigue, danger, combat, sol.
	float CohesionOf(const FABSoldier& S) const;
	// Le point où il doit aller en priorité s'il est trop loin de sa place, sinon Fallback.
	FVector2D StayInFormation(const FABSoldier& S, const FVector2D& Fallback) const;

	// Au début de la bataille : les lanciers déployés près d'archers alliés les prennent sous leur garde.
	void AssignGuards();
	void OfficerShouts(FABSquadState& Squad);
	// État neutre des troupes loin du combat : qui y entre ou en sort, et le but de la troupe.
	void UpdateNeutral(float Dt);
	// Officier tombé : délai de confusion, remplaçant, regroupement. Officier vivant : revoit l'objectif de la troupe.
	void UpdateLeadership(float Dt);
	FVector2D SquadObjective(const FABSquadState& Squad) const;
	FVector2D SafePointFor(const FABSquadState& Squad) const;
	// Ce soldat suit sa troupe en état neutre au lieu de réfléchir seul.
	bool FollowsNeutralSquad(const FABSoldier& S) const;
	void ApplyNeutral(FABSoldier& S);
	bool Hears(const FABSoldier& S, const FABSquadState& Squad) const;

	// Épuisement : une seule jauge, physique et nerveuse.
	void UpdateExhaustion(FABSoldier& S, float Dt);
	// Fait monter l'épuisement (freiné par l'expérience, le rang, l'officier, les camarades).
	void Exhaust(FABSoldier& S, float Amount) const;
	// Plancher sous lequel le repos ne le fait pas redescendre : ses blessures.
	float ExhaustionFloor(const FABSoldier& S) const;
	// Part d'épuisement, de 0 à 1.
	static float Spent(const FABSoldier& S) { return FMath::Clamp(S.Exhaustion / 100.f, 0.f, 1.f); }
	void StartFleeing(FABSoldier& S);
	void Witness(const FABSoldier& Subject, float AllyAmount, float EnemyRelief);

	// Déplacement et combat
	void Move(FABSoldier& S, float Dt);
	void Melee(FABSoldier& S, float Dt);
	void Shoot(FABSoldier& S, float Dt);
	void Strike(FABSoldier& Attacker, FABSoldier& Defender);
	// Un coup qui porte : score de blessure 0-100 + bonus ; critique (faille) à 95 ou plus, sinon l'armure se soustrait.
	// Le score se lit sur la graduation : effet selon la zone, PV perdus. Vrai si le soldat perd des PV.
	bool ApplyDamage(FABSoldier& Victim, const FABHit& Hit);
	// L'effet d'un palier de la graduation (1 à 5) sur une zone.
	void ApplyWoundEffect(FABSoldier& V, EABBodyZone Zone, int32 Band);
	// Un coup arrêté par l'armure peut l'abîmer (permanent, temporaire ou gênant).
	void WearArmor(FABSoldier& V, EABBodyZone Zone, float Stopped, EABWeaponHead Head);
	// Blessures : saignement, effets passagers, pansement.
	void UpdateWounds(FABSoldier& S, float Dt);
	// À l'écart de la mêlée : répare l'armure, ou retire une pièce gênante.
	void UpdateArmorCare(FABSoldier& S, float Dt);
	// Pavois : le poser quand il tire, le reprendre pour bouger, le relever s'il est renversé.
	void UpdatePavise(FABSoldier& S, float Dt);
	// À 0 PV : à terre, hors de combat.
	void Fall(FABSoldier& S);
	EABBodyZone ChooseMeleeZone(const FABSoldier& Attacker, const FABSoldier& Defender);
	// Allonge de son arme (cm, sans le corps).
	float ReachOf(const FABSoldier& S) const;
	// Le point From est-il devant lui (à moins de FrontAngle) ? Derrière (au-delà de 180 − FrontAngle) ?
	bool IsInFront(const FABSoldier& S, const FVector2D& From) const;
	bool IsBehind(const FABSoldier& S, const FVector2D& From) const;
	// Blessures et pièces faussées : attaque × AttackFactor, défense × DefenseFactor.
	float AttackFactor(const FABSoldier& S) const;
	float DefenseFactor(const FABSoldier& S) const;

	// --- Grille spatiale ---
	// Le terrain est découpé en cases ; chaque case connaît les soldats qui s'y trouvaient au début du pas.
	// Une recherche « qui est à moins de R d'ici ? » ne regarde que les cases touchées, au lieu de toute l'armée.
	// Exacte : elle rend toujours TOUS les soldats qui peuvent être à moins de R (et parfois quelques-uns de plus,
	// que la boucle écarte ensuite avec son propre test de distance), dans l'ordre croissant des Id, comme
	// l'ancienne boucle sur tous les soldats. Le résultat de la bataille est donc identique au calcul complet.
	void BuildGrid();
	// Un soldat a bougé pendant le pas : la grille élargit ses recherches de son déplacement (elle reste exacte).
	void NoteMoved(const FABSoldier& S);
	void GatherNear(const FVector2D& Point, float Radius, FABNearList& Out) const;
	// Comme GatherNear autour du soldat, plus sa zone de tir s'il en a une (sans doublon, par Id croissant).
	void GatherSight(const FABSoldier& S, const FABSight& Sight, float Radius, FABNearList& Out) const;
	// Jusqu'où il peut voir quoi que ce soit (portée de son cône, ou ce qu'il sent tout près).
	float SightRadius(const FABSoldier& S) const;

	// Outils
	void UpdateSquads();
	void CheckEnd();
	bool IsRanged(const FABSoldier& S) const;
	bool IsMounted(const FABSoldier& S) const;
	// A encore sa lance en main, à pied.
	bool HasSpear(const FABSoldier& S) const;
	// --- Projectiles ---
	// Le bouclier d'un soldat, objet réel : centre, normale (face avant) et demi-taille. Faux s'il n'en a pas.
public:
	bool GetShield(const FABSoldier& S, FVector& OutCenter, FVector& OutNormal, float& OutHalfSize) const;
	// Ecart type du cône de précision (degrés). bAssumeSteady : comme s'il était déjà posé.
	float AimSpread(const FABSoldier& S, bool bAssumeSteady, float Dist) const;
	// Bonus d'immobilité de l'archer pour sa prochaine flèche : 0 à la 1re, 1 à partir de la SteadyFullShot-ième.
	float SteadyFactor(const FABSoldier& S) const;
private:
	void UpdateProjectiles(float Dt);
	bool Launch(FABSoldier& S, const FABSoldier& Target);	// faux = trajectoire bloquée, pas de tir
	// Angle de tir (degrés) pour atteindre un point à Dist et à la hauteur Z. bHigh : la solution haute (en cloche).
	bool SolvePitch(const FABSoldier& S, float Dist, float TargetZ, bool bHigh, float& OutPitch) const;
	// Temps de vol (s) d'une flèche tirée à Pitch jusqu'à Dist à l'horizontale.
	float FlightTimeTo(const FABSoldier& S, float Dist, float Pitch) const;
	// Suit une trajectoire sans la tirer. Renvoie le soldat touché en premier (son corps, ou son bouclier si bOutShield), INDEX_NONE : le sol.
	int32 TraceFlight(const FABSoldier& S, float Yaw, float Pitch, int32 OnlyTargetId, bool& bOutShield) const;
	float EstimateHitChance(const FABSoldier& S, const FABSoldier& Target) const;
	void ProjectileImpact(FABProjectile& P, FABSoldier* Victim);
	// Le segment A→B touche-t-il le corps (cylindre) ou le bouclier du soldat ? OutT : fraction du segment.
	bool SegmentHitsBody(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const;
	bool SegmentHitsShield(const FVector& A, const FVector& B, const FABSoldier& O, float& OutT) const;
	// Le segment A→B touche-t-il un pavois debout d'un autre camp que Team ? Renvoie son indice (INDEX_NONE sinon).
	int32 SegmentHitsPavise(const FVector& A, const FVector& B, int32 Team, float& OutT) const;
	float BodyRadius(const FABSoldier& S) const;
	float BodyHeight(const FABSoldier& S) const;
	const UABTroopData* TroopOf(const FABSoldier& S) const;
	FVector2D FleePoint(const FABSoldier& S) const;

	UPROPERTY() TArray<FABSquadState> Squads;
	UPROPERTY() TArray<FABSoldier> Soldiers;
	UPROPERTY() TArray<FABProjectile> Projectiles;
	UPROPERTY() TArray<FABPavise> Pavises;
	UPROPERTY() TObjectPtr<AABBattleRenderer> Renderer;	// dessine toute la bataille
	UPROPERTY() TObjectPtr<UABTerrainSubsystem> Terrain;	// le sol (nul = sol plat)
	UPROPERTY() TObjectPtr<const UABBehaviorTuning> Tuning;
	UPROPERTY() TObjectPtr<UABBehaviorTuning> DefaultTuning;
	UPROPERTY() TObjectPtr<UABBehaviorTuning> RuntimeTuning;
	UPROPERTY() TObjectPtr<const UABBehaviorTuning> SourceTuning;

	// Pour chaque camp : centre de sa zone et direction « vers l'ennemi ».
	FVector2D TeamHome[2] = { FVector2D(-10000.f, 0.f), FVector2D(10000.f, 0.f) };
	FVector2D TeamForward[2] = { FVector2D(1.f, 0.f), FVector2D(-1.f, 0.f) };

	FRandomStream Rng;
	float Accumulator = 0.f;
	float BattleTime = 0.f;
	int32 Winner = INDEX_NONE;
	bool bRunning = false;
	bool bOver = false;

	// Grille spatiale (voir BuildGrid). Origine et taille des cases en cm.
	FVector2D GridOrigin = FVector2D::ZeroVector;
	float GridCell = 1000.f;
	int32 GridW = 0;
	int32 GridH = 0;
	TArray<int32> GridStart;	// pour chaque case, où commencent ses soldats dans GridIds (une case de plus à la fin)
	TArray<int32> GridIds;		// les Id des soldats, rangés case par case, par Id croissant dans chaque case
	float GridSlack = 0.f;		// le plus grand déplacement d'un soldat depuis la construction de la grille
	float ThreatRadiusMax = 0.f;	// le plus grand cercle de menace possible (ThreatAt)

	// Cartes de chaleur (voir BuildHeat). Cases de HeatCellSize ; blobs = HeatBlobFactor × HeatBlobFactor cases fines.
	static constexpr int32 HeatBlobFactor = 4;
	FVector2D HeatOrigin = FVector2D::ZeroVector;
	float HeatCellSize = 400.f;
	int32 HeatW = 0;
	int32 HeatH = 0;
	int32 BlobW = 0;
	int32 BlobH = 0;
	TArray<float> HeatFine[2];	// par camp qui chauffe
	TArray<float> HeatBlob[2];
	// Brouillard : dernier instant où chaque camp a vu un soldat de chaque troupe ennemie (SquadSeen[camp][troupe]).
	TArray<double> SquadSeen[2];
	double FogLastTime = 0.0;
	TArray<FVector2D> SquadSeenPos[2];	// où chaque camp a vu chaque troupe ennemie pour la dernière fois
	TArray<uint8> FogVisible[2];	// par camp : cases vues en ce moment
	TArray<uint8> FogExplored[2];	// par camp : cases déjà vues un jour
	TArray<uint8> FogVisibleNext[2];	// carte en cours de construction, par tranches
	int32 FogCW = 0;
	int32 FogCH = 0;
	void UpdateFogMap();
	void UpdateOverlay();
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> OverlayMesh;
	double OverlayLast = 0.0;
	int64 OverlayKey = INDEX_NONE;
	int32 HeatVersion = 0;
	int32 FogVersion = 0;
	int32 FogStepCounter = 0;
	int32 GuardStepCounter = 0;
	int32 NeutralStepCounter = 0;
	UPROPERTY() TObjectPtr<class UMaterialInterface> OverlayMaterial;
	int32 HeatStepCounter = 0;
	int32 ControlStepCounter = 0;
	// Cartes du terrain et des flèches (cases de MapCell, origine fixe pour la bataille).
	static constexpr float MapCell = 800.f;
	FVector2D MapOrigin = FVector2D::ZeroVector;
	int32 MapW = 0;
	int32 MapH = 0;
	TArray<FABLayerDef> LayerDefs;
	TArray<FABStampRule> StampRules;
	TArray<FABLayerWeight> LayerWeights;
	TArray<int32> ClassRows[3];	// lignes de LayerWeights non nulles par type
	TArray<float> LayerMaps[static_cast<int32>(EABLayer::Count) * 2];	// [couche * 2 + camp] ; couche commune : camp 0

	// Mesures du test de charge.
	float StepMs = 0.f;
	float PhaseMs[PhaseCount] = {};
	float HeatSubMs[4] = {};	// durée d'un rafraîchissement de la chaleur : préparation+brouillard, empreintes, blobs, contrôle
	float DecideSubMs[5] = {};	// durée des décisions à chaque pas : cri, officiers et cavaliers, archers, fantassins, nombre de soldats qui réfléchissent
	double ArcherAcc[3] = {};	// archers, ce pas-ci : menaces proches, recherche des cibles, tirs « en pensée »
	float ArcherSubMs[3] = {};
	TArray<int32> Thinkers;		// les soldats qui réfléchissent à ce pas (tampon réutilisé)
	float RealtimeRatio = 1.f;
	float WindowSimulated = 0.f;	// secondes de bataille calculées dans la fenêtre de mesure
	float WindowElapsed = 0.f;		// secondes écoulées dans la fenêtre de mesure
};
