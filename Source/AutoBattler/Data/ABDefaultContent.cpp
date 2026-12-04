#include "Data/ABDefaultContent.h"
#include "Data/ABTroopData.h"
#include "Data/ABArmyPreset.h"
#include "Engine/StaticMesh.h"
#include "GameplayTagContainer.h"

namespace
{
	FGameplayTagContainer MakeTags(std::initializer_list<const TCHAR*> Names)
	{
		FGameplayTagContainer Out;
		for (const TCHAR* Name : Names)
		{
			Out.AddTag(FGameplayTag::RequestGameplayTag(FName(Name)));
		}
		return Out;
	}

	UStaticMesh* LoadShape(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}

	constexpr float M = 100.f; // 1 mètre = 100 unités Unreal

	FABWeaponOption Weapon(EABWeaponSize Size, EABWeaponHead Head, float Weight = 1.f)
	{
		FABWeaponOption O;
		O.Size = Size;
		O.Head = Head;
		O.Weight = Weight;
		return O;
	}
}

UABTroopData* ABDefaultContent::MakeArcher(UObject* Outer)
{
	UABTroopData* T = NewObject<UABTroopData>(Outer, TEXT("Troop_Archer"));
	T->DisplayName = FText::FromString(TEXT("Archer"));
	T->Tags = MakeTags({ TEXT("Troop.Ranged.Archer") });
	T->PointCost = 100;
	T->Soldiers = 100; T->Files = 20; T->Spacing = 1.5f * M;
	T->HitPoints = 60; T->AttackInterval = 1.8f;
	T->MeleeAttack = 4; T->MeleeDefense = 4;
	// Archer anglais : l'arc d'abord ; peu d'armure (surtout la tête et le torse), au contact une dague,
	// une épée courte ou un maillet, parfois une bocle.
	T->ArmorHead = 30; T->ArmorTorso = 20; T->ArmorArms = 5; T->ArmorLegs = 0;
	T->WeaponOptions = { Weapon(EABWeaponSize::Short, EABWeaponHead::Plain, 2.f), Weapon(EABWeaponSize::OneHand, EABWeaponHead::Sword),
		Weapon(EABWeaponSize::OneHand, EABWeaponHead::Mace) };
	T->ShieldType = EABShieldType::Buckler; T->ShieldChance = 0.3f;
	T->Range = 220 * M; T->ReloadTime = 6; T->Ammo = 24;
	T->ProjectileSpeed = 55 * M; T->ProjectileMass = 0.07f; T->AimSpread = 0.8f;	// arc long, flèche de guerre
	T->WalkSpeed = 1.5f * M; T->RunSpeed = 3.5f * M;
	T->BaseExperience = 0.5f; T->VisionRange = 80 * M;
	T->DefaultOrders.Movement = EABMovement::HoldPosition;
	T->DefaultOrders.Aggression = EABAggression::AttackOnSight;
	T->DefaultOrders.Formation = EABFormation::Line;
	T->SoldierMesh = LoadShape(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	T->SoldierScale = FVector(0.45f, 0.45f, 1.6f);
	return T;
}

UABTroopData* ABDefaultContent::MakeManAtArms(UObject* Outer)
{
	UABTroopData* T = NewObject<UABTroopData>(Outer, TEXT("Troop_ManAtArms"));
	T->DisplayName = FText::FromString(TEXT("Homme d'armes"));
	T->Tags = MakeTags({ TEXT("Troop.Infantry.ManAtArms") });
	T->PointCost = 150;
	T->Soldiers = 100; T->Files = 20; T->Spacing = 1.f * M;
	T->HitPoints = 100; T->AttackInterval = 1.5f;
	T->MeleeAttack = 10; T->MeleeDefense = 12; T->ChargeBonus = 3;
	// Bien armurés, surtout tête et torse. Préférence « une main » (jalon 1 : arme à une main + écu),
	// mais les mieux armurés délaissent souvent l'écu pour une arme à deux mains ou d'hast.
	T->ArmorHead = 60; T->ArmorTorso = 55; T->ArmorArms = 40; T->ArmorLegs = 20;
	T->WeaponOptions = { Weapon(EABWeaponSize::OneHand, EABWeaponHead::Sword, 3.f), Weapon(EABWeaponSize::OneHand, EABWeaponHead::Mace),
		Weapon(EABWeaponSize::OneHand, EABWeaponHead::Axe), Weapon(EABWeaponSize::TwoHand, EABWeaponHead::Sword),
		Weapon(EABWeaponSize::TwoHand, EABWeaponHead::Axe), Weapon(EABWeaponSize::Polearm, EABWeaponHead::Mace),
		Weapon(EABWeaponSize::Polearm, EABWeaponHead::Axe) };
	T->bHasWeaponPreference = true; T->PreferredSize = EABWeaponSize::OneHand;
	T->ShieldType = EABShieldType::Ecu;
	T->WalkSpeed = 1.3f * M; T->RunSpeed = 3.f * M;
	T->BaseExperience = 0.6f; T->VisionRange = 60 * M;
	T->DefaultOrders.Movement = EABMovement::AdvanceTo;
	T->DefaultOrders.Aggression = EABAggression::AttackOnSight;
	T->DefaultOrders.Formation = EABFormation::Line;
	T->SoldierMesh = LoadShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	T->SoldierScale = FVector(0.55f, 0.55f, 1.7f);
	return T;
}

UABTroopData* ABDefaultContent::MakeSpearman(UObject* Outer)
{
	UABTroopData* T = NewObject<UABTroopData>(Outer, TEXT("Troop_Spearman"));
	T->DisplayName = FText::FromString(TEXT("Lancier"));
	T->Tags = MakeTags({ TEXT("Troop.Infantry.Spear") });
	T->PointCost = 110;
	T->Soldiers = 100; T->Files = 20; T->Spacing = 0.9f * M;
	T->HitPoints = 80; T->AttackInterval = 1.6f;
	T->MeleeAttack = 7; T->MeleeDefense = 9; T->AntiCavalry = 10;
	T->ArmorHead = 45; T->ArmorTorso = 35; T->ArmorArms = 20; T->ArmorLegs = 10;
	T->WeaponOptions = { Weapon(EABWeaponSize::Spear, EABWeaponHead::Plain) };
	// Quand l'ennemi a passé la pointe : une dague le plus souvent, parfois une épée.
	T->SidearmOptions = { Weapon(EABWeaponSize::Short, EABWeaponHead::Plain), Weapon(EABWeaponSize::Short, EABWeaponHead::Plain),
		Weapon(EABWeaponSize::OneHand, EABWeaponHead::Sword) };
	T->bGuardsArchers = true;	// déployés près d'archers, ils les protègent
	T->WalkSpeed = 1.4f * M; T->RunSpeed = 3.2f * M;
	T->BaseExperience = 0.4f; T->VisionRange = 60 * M;
	T->DefaultOrders.Movement = EABMovement::HoldPosition;
	T->DefaultOrders.Aggression = EABAggression::AttackOnSight;
	T->DefaultOrders.Formation = EABFormation::Line;
	T->SoldierMesh = LoadShape(TEXT("/Engine/BasicShapes/Cone.Cone"));
	T->SoldierScale = FVector(0.5f, 0.5f, 1.8f);
	return T;
}

UABTroopData* ABDefaultContent::MakeLightCavalry(UObject* Outer)
{
	UABTroopData* T = NewObject<UABTroopData>(Outer, TEXT("Troop_LightCavalry"));
	T->DisplayName = FText::FromString(TEXT("Cavalerie légère"));
	T->Tags = MakeTags({ TEXT("Troop.Cavalry.Light") });
	T->PointCost = 140;
	T->Soldiers = 10; T->Files = 5; T->Spacing = 2.5f * M;
	T->HitPoints = 80; T->AttackInterval = 1.5f;
	T->MeleeAttack = 7; T->MeleeDefense = 5; T->ChargeBonus = 6;
	T->ArmorHead = 35; T->ArmorTorso = 30; T->ArmorArms = 15; T->ArmorLegs = 10;
	T->WeaponOptions = { Weapon(EABWeaponSize::Spear, EABWeaponHead::Plain, 3.f), Weapon(EABWeaponSize::OneHand, EABWeaponHead::Sword) };
	T->ShieldType = EABShieldType::Targe;
	T->bMounted = true;
	T->WalkSpeed = 4.f * M; T->RunSpeed = 9.f * M;
	T->BaseExperience = 0.5f; T->VisionRange = 100 * M;
	T->DefaultOrders.Movement = EABMovement::AdvanceTo;
	T->DefaultOrders.Aggression = EABAggression::AvoidExceptTargetsAvoidY;
	T->DefaultOrders.AggressionTargets = MakeTags({ TEXT("Troop.Ranged.Archer") });
	T->DefaultOrders.AvoidTargets = MakeTags({ TEXT("Troop.Infantry.Spear") });
	T->DefaultOrders.Formation = EABFormation::Column;
	T->SoldierMesh = LoadShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	T->SoldierScale = FVector(2.0f, 0.8f, 1.4f); // plus long : un cheval
	return T;
}

UABArmyPreset* ABDefaultContent::MakeDemoArmy(UObject* Outer)
{
	UABArmyPreset* Army = NewObject<UABArmyPreset>(Outer);
	Army->DisplayName = FText::FromString(TEXT("Armée de démonstration"));

	UABTroopData* MaA = MakeManAtArms(Army);
	UABTroopData* Archer = MakeArcher(Army);
	UABTroopData* Spear = MakeSpearman(Army);
	UABTroopData* Cavalry = MakeLightCavalry(Army);

	auto Add = [Army](UABTroopData* Troop, float X, float Y, bool bOfficer = false)
	{
		FABSquadSpawn S;
		S.Troop = Troop;
		S.Position = FVector2D(X * M, Y * M);
		S.bHasOfficer = bOfficer;
		Army->Squads.Add(S);
	};

	// Test des 4 troupes du jalon 1 (X = vers l'ennemi, Y = sur le côté, en mètres). Chaque troupe a un officier.
	// Devant : hommes d'armes sur les ailes, lanciers au centre (loin des archers : ils avancent comme des hommes d'armes).
	// Derrière : deux troupes d'archers, chacune avec des lanciers juste devant elle qui la protègent.
	// Sur l'aile droite : cinq troupes de cavalerie légère (test de Pierre : beaucoup de cavalerie).
	// Toutes du même côté : la zone ennemie étant tournée de 180°, la cavalerie adverse est sur l'autre aile du terrain
	// et les deux cavaleries ne se rencontrent pas d'entrée (elles vont aux archers et à l'infanterie d'en face).
	Add(MaA, 10, -12, /*bOfficer*/ true);
	Add(Spear, 10, 0, /*bOfficer*/ true);
	Add(MaA, 10, 12, /*bOfficer*/ true);
	Add(Spear, -8, 0, /*bOfficer*/ true);		// garde des archers du centre
	Add(Spear, -8, -16, /*bOfficer*/ true);	// garde des archers de gauche
	Add(Archer, -15, 0, /*bOfficer*/ true);
	Add(Archer, -15, -16, /*bOfficer*/ true);
	Add(Cavalry, 0, 28, /*bOfficer*/ true);		// aile droite, premier rang
	Add(Cavalry, 0, 44, /*bOfficer*/ true);
	Add(Cavalry, 0, 60, /*bOfficer*/ true);
	Add(Cavalry, -14, 36, /*bOfficer*/ true);	// second rang
	Add(Cavalry, -14, 52, /*bOfficer*/ true);
	return Army;
}
