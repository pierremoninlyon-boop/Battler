#pragma once

#include "CoreMinimal.h"

// Cartes d'influence en couches (cases de 8 m). Une couche = un fait sur le terrain (danger des flèches, couvert, goulot...).
// Trois tables, en données, décrivent tout le système (voir ABInfluence::Weights dans ABBattleInfluence.cpp) :
//   1. FABLayerDef     : les couches (par camp ou communes, retombée, plafond) ;
//   2. FABStampRule    : « quand tel événement arrive, pose telle quantité sur telle couche, dans tel rayon » ;
//   3. FABLayerWeight  : « un soldat de tel type est attiré (+) ou repoussé (-) par telle couche » (table type x couche).
// Ajouter une interaction = ajouter une ligne (et une couche si le fait est nouveau). Le moteur ne change pas.

enum class EABLayer : uint8
{
	ArrowDanger,	// flèches tombées (par camp visé)
	Casualty,		// hommes tombés (par camp qui les a perdus)
	Fear,			// soldats qui fuient (par camp)
	ChargeDanger,	// cavaliers lancés (par camp menacé)
	Cover,			// forêt : couvert (commune)
	ShieldBearers,	// porteurs de bouclier alliés, recomptés à chaque rafraîchissement (par camp)
	Blocked,		// terrain bloquant : forêt, eau, obstacles, forte pente (commune)
	Choke,			// goulot entre deux obstacles (commune)
	HighGround,		// plus haut que les alentours (commune)
	Hollow,			// plus bas que les alentours : creux (commune)
	Objective,		// peinte par le joueur : à rejoindre (par camp)
	HoldZone,		// peinte : à tenir (par camp)
	AvoidZone,		// peinte : à éviter (par camp)
	Control,		// force alliée - force ennemie, de -1 à 1, calculée depuis la chaleur (par camp) : ligne de front, flancs exposés
	Vulnerability,	// tension forte (les deux camps forts) et contrôle faible : brèches, points faibles (commune)
	Count
};

enum class EABInfluenceEvent : uint8
{
	ArrowImpact,	// acteur = tireur
	SoldierFell,	// acteur = le soldat tombé ou mort
	SoldierFled,	// acteur = le fuyard
	ChargeStep,		// acteur = le cavalier lancé, à chaque rafraîchissement
	Count
};

enum class EABMoverClass : uint8
{
	Foot,
	Ranged,
	Rider,
	Count
};

struct FABLayerDef
{
	EABLayer Layer;
	bool bPerTeam;		// faux : une seule carte commune
	float HalfLife;		// secondes pour retomber de moitié ; 0 = ne retombe pas
	float Max;			// plafond par case
};

struct FABStampRule
{
	EABInfluenceEvent Event;
	EABLayer Layer;
	bool bOnEnemyOfActor;	// vrai : posée côté ennemi de l'acteur (le visé) ; faux : côté de l'acteur
	float Amount;			// au centre ; la moitié sur les cases voisines dans le rayon
	int32 Radius;			// en cases
};

struct FABLayerWeight
{
	EABLayer Layer;
	float Foot;				// poids par type : positif attire, négatif repousse (fraction de la distance de regard)
	float Ranged;
	float Rider;
	EABLayer Gate;			// couche qui allume ce poids (sur sa case, côté de son camp) ; Count = toujours allumé
	float GateSaturation;	// valeur de la couche qui allume à fond
	float NearTargetFactor;	// × ce facteur quand sa cible est proche (cavalerie : ignore le terrain bloquant près de la proie)
};

// Les couches lues sur la case du soldat (côté de son camp), pour allumer les poids à déclencheur.
struct FABInfluenceGates
{
	float Value[static_cast<int32>(EABLayer::Count)] = {};
};
