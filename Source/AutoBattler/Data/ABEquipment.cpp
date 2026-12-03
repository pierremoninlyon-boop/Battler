#include "Data/ABEquipment.h"
#include "Data/ABTroopData.h"

namespace
{
	constexpr uint8 ZH = 1 << static_cast<int32>(EABBodyZone::Head);
	constexpr uint8 ZT = 1 << static_cast<int32>(EABBodyZone::Torso);
	constexpr uint8 ZA = 1 << static_cast<int32>(EABBodyZone::Arms);
	constexpr uint8 ZL = 1 << static_cast<int32>(EABBodyZone::Legs);

	// ---------------------------------------------------------------
	// Matériaux : dégâts retirés par coup (taille, estoc, contondant), usure, défauts.
	// Le rembourré amortit un peu tout, surtout le contondant.
	// La maille arrête très bien la taille, moins l'estoc, presque pas le contondant.
	// Les plates arrêtent presque tout sauf le contondant, mais ont des défauts (aisselles, visière, articulations).
	// ---------------------------------------------------------------
	const FABMaterialStats Materials[] =
	{
		/* Padded */ { { 5.f,  4.f, 6.f }, 0.012f, 0.f },
		/* Mail   */ { { 14.f, 7.f, 3.f }, 0.006f, 0.04f },
		/* Plate  */ { { 25.f, 22.f, 9.f }, 0.004f, 0.12f },
	};

	// ---------------------------------------------------------------
	// Armes principales (fournies avec la troupe). Zones : tête, torse, bras, jambes.
	// ---------------------------------------------------------------
	const FABWeaponStats MainWeapons[] =
	{
		{ TEXT("Epee"),   TEXT("épée"),             { 30.f, 24.f, 0.f }, 0.3f, { 1.2f, 1.f, 1.2f, 0.8f } },
		{ TEXT("Lance"),  TEXT("lance"),            { 0.f, 28.f, 0.f },  0.2f, { 0.8f, 1.4f, 0.8f, 0.8f } },
		{ TEXT("Arc"),    TEXT("arc"),              { 0.f, 0.f, 0.f },   0.f,  { 1.f, 1.f, 1.f, 1.f } },	// ne sert pas au contact
		{ TEXT("Poings"), TEXT("poings"),           { 0.f, 0.f, 6.f },   0.f,  { 1.5f, 1.f, 1.f, 0.5f } },
	};

	// Armes d'appoint, achetées sur le budget. Un archer s'en sert au contact.
	struct FSidearm { FABWeaponStats Stats; float Cost; };
	const FSidearm Sidearms[] =
	{
		{ { TEXT("Dague"),      TEXT("dague"),        { 0.f, 14.f, 0.f },  0.8f, { 1.2f, 1.f, 0.8f, 0.6f } }, 3.f },
		{ { TEXT("EpeeCourte"), TEXT("épée courte"),  { 18.f, 14.f, 0.f }, 0.3f, { 1.2f, 1.f, 1.2f, 0.8f } }, 8.f },
		{ { TEXT("Maillet"),    TEXT("maillet"),      { 0.f, 0.f, 22.f },  0.f,  { 1.5f, 1.f, 1.f, 0.5f } }, 4.f },
	};

	// ---------------------------------------------------------------
	// Pièces d'armure. Zones couvertes : ZH tête, ZT torse, ZA bras, ZL jambes. Coût en « points d'équipement » (le budget de la troupe est dans la même unité).
	// ---------------------------------------------------------------
	const FABArmorPiece Pieces[] =
	{
		{ TEXT("Gambison"),            TEXT("gambison"),             10.f, EABArmorMaterial::Padded, ZT | ZA, TEXT("CorpsRembourre") },
		{ TEXT("Cale"),                TEXT("cale rembourrée"),      2.f,  EABArmorMaterial::Padded, ZH,     TEXT("TeteRembourree") },
		{ TEXT("ChaussesRembourrees"), TEXT("chausses rembourrées"), 4.f,  EABArmorMaterial::Padded, ZL,     TEXT("JambesRembourrees") },
		{ TEXT("Haubergeon"),          TEXT("haubergeon"),           25.f, EABArmorMaterial::Mail,   ZT | ZA, TEXT("CorpsMaille") },
		{ TEXT("Camail"),              TEXT("camail"),               8.f,  EABArmorMaterial::Mail,   ZH,     TEXT("TeteMaille") },
		{ TEXT("ChaussesMaille"),      TEXT("chausses de maille"),   12.f, EABArmorMaterial::Mail,   ZL,     TEXT("JambesMaille") },
		{ TEXT("Chapel"),              TEXT("chapel de fer"),        8.f,  EABArmorMaterial::Plate,  ZH,     TEXT("Casque") },
		{ TEXT("Bassinet"),            TEXT("bassinet"),             15.f, EABArmorMaterial::Plate,  ZH,     TEXT("Casque") },
		{ TEXT("Brigandine"),          TEXT("brigandine"),           30.f, EABArmorMaterial::Plate,  ZT,     TEXT("TorsePlates") },
		{ TEXT("BrasArmure"),          TEXT("bras d'armure"),        20.f, EABArmorMaterial::Plate,  ZA,     TEXT("BrasPlates") },
		{ TEXT("HarnoisJambes"),       TEXT("harnois de jambes"),    20.f, EABArmorMaterial::Plate,  ZL,     TEXT("JambesPlates") },
	};

	const FName SidearmSlot(TEXT("ArmeAppoint"));
}

const FABMaterialStats& ABEquipment::GetMaterial(EABArmorMaterial Material)
{
	return Materials[static_cast<int32>(Material)];
}

const FABWeaponStats* ABEquipment::FindWeapon(FName Id)
{
	for (const FABWeaponStats& W : MainWeapons)
	{
		if (W.Id == Id) { return &W; }
	}
	return FindSidearm(Id);
}

const FABArmorPiece* ABEquipment::FindPiece(FName Id)
{
	for (const FABArmorPiece& P : Pieces)
	{
		if (P.Id == Id) { return &P; }
	}
	return nullptr;
}

const FABWeaponStats* ABEquipment::FindSidearm(FName Id)
{
	for (const FSidearm& S : Sidearms)
	{
		if (S.Stats.Id == Id) { return &S.Stats; }
	}
	return nullptr;
}

float ABEquipment::SidearmCost(FName Id)
{
	for (const FSidearm& S : Sidearms)
	{
		if (S.Stats.Id == Id) { return S.Cost; }
	}
	return 0.f;
}

void ABEquipment::Outfit(const UABTroopData& Troop, FRandomStream& Rng, TArray<FABArmorLayer>& OutLayers, FName& OutSidearm, FString& OutSummary)
{
	OutLayers.Reset();
	OutSidearm = NAME_None;
	OutSummary.Reset();

	// 1. Le budget de ce soldat : la moyenne de la troupe, plus ou moins un écart.
	float Budget = Troop.EquipmentBudget * (1.f + Rng.FRandRange(-Troop.BudgetSpread, Troop.BudgetSpread));
	OutSummary = FString::Printf(TEXT("budget %.0f :"), Budget);

	// 2. La liste de priorités de la troupe, un peu mélangée : deux pièces voisines peuvent s'inverser.
	TArray<FName> Order = Troop.EquipmentPriorities;
	for (int32 i = 0; i + 1 < Order.Num(); ++i)
	{
		if (Rng.FRand() < Troop.PriorityShuffle)
		{
			Order.Swap(i, i + 1);
			++i;	// on ne fait pas glisser une pièce de plusieurs places
		}
	}

	// 3. On achète dans l'ordre ce qu'on peut se payer. Une pièce trop chère est sautée : on continue avec la suivante.
	TSet<FName> TakenSlots;
	for (const FName& Id : Order)
	{
		if (const FABArmorPiece* Piece = FindPiece(Id))
		{
			if (TakenSlots.Contains(Piece->Slot) || Piece->Cost > Budget)
			{
				continue;
			}
			Budget -= Piece->Cost;
			TakenSlots.Add(Piece->Slot);
			for (int32 Z = 0; Z < ABZoneCount; ++Z)
			{
				if (Piece->ZoneMask & (1 << Z))
				{
					FABArmorLayer Layer;
					Layer.Zone = static_cast<EABBodyZone>(Z);
					Layer.Material = Piece->Material;
					Layer.PieceId = Piece->Id;
					OutLayers.Add(Layer);
				}
			}
			OutSummary += FString::Printf(TEXT(" %s,"), Piece->Name);
		}
		else if (const FABWeaponStats* Weapon = FindSidearm(Id))
		{
			const float Cost = SidearmCost(Id);
			if (TakenSlots.Contains(SidearmSlot) || Cost > Budget)
			{
				continue;
			}
			Budget -= Cost;
			TakenSlots.Add(SidearmSlot);
			OutSidearm = Id;
			OutSummary += FString::Printf(TEXT(" %s,"), Weapon->Name);
		}
	}
	OutSummary.RemoveFromEnd(TEXT(","));

	// 4. Les couches se portent de l'intérieur (rembourré) vers l'extérieur (plates).
	OutLayers.StableSort([](const FABArmorLayer& X, const FABArmorLayer& Y) { return X.Material < Y.Material; });
}

float ABEquipment::Protection(const TArray<FABArmorLayer>& Layers, EABBodyZone Zone, EABDamageType Type)
{
	float Total = 0.f;
	for (const FABArmorLayer& Layer : Layers)
	{
		if (Layer.Zone == Zone)
		{
			Total += GetMaterial(Layer.Material).Reduction[static_cast<int32>(Type)] * Layer.Integrity;
		}
	}
	return Total;
}

const TCHAR* ABEquipment::ZoneName(EABBodyZone Zone)
{
	switch (Zone)
	{
	case EABBodyZone::Head: return TEXT("tête");
	case EABBodyZone::Torso: return TEXT("torse");
	case EABBodyZone::Arms: return TEXT("bras");
	case EABBodyZone::Legs: return TEXT("jambes");
	default: return TEXT("?");
	}
}

const TCHAR* ABEquipment::DamageTypeName(EABDamageType Type)
{
	switch (Type)
	{
	case EABDamageType::Cut: return TEXT("taille");
	case EABDamageType::Thrust: return TEXT("estoc");
	case EABDamageType::Blunt: return TEXT("contondant");
	default: return TEXT("?");
	}
}
