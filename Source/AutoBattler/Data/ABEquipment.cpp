#include "Data/ABEquipment.h"
#include "Data/ABTroopData.h"
#include "Simulation/ABSoldierState.h"

namespace
{
	// ---------------------------------------------------------------
	// Tailles d'armes : l'allonge est la seule vraie valeur. Le plus long frappe en premier quand on s'approche ;
	// trop près (sous la moitié de son allonge), une arme longue frappe mal.
	// ---------------------------------------------------------------
	const FABWeaponSizeStats Sizes[] =
	{
		/* Short   */ { TEXT("arme courte"),    50.f,  true  },
		/* OneHand */ { TEXT("arme à une main"), 100.f, true  },
		/* TwoHand */ { TEXT("arme à deux mains"), 150.f, false },
		/* Polearm */ { TEXT("arme d'hast"),    220.f, false },
		/* Spear   */ { TEXT("lance"),          300.f, false },
	};

	// ---------------------------------------------------------------
	// Boucliers. Plus grand : plus de protection, mais plus lourd et plus solide.
	// ---------------------------------------------------------------
	const FABShieldStats Shields[] =
	{
		/* None    */ { TEXT("aucun"),  0.f,  0.f,  0.f, 0.f,  0.f },
		/* Buckler */ { TEXT("bocle"),  10.f, 0.f,  0.5f, 30.f, 18.f },
		/* Targe   */ { TEXT("targe"),  20.f, 0.f,  1.5f, 60.f, 28.f },
		/* Ecu     */ { TEXT("écu"),    25.f, 10.f, 2.f,  80.f, 35.f },
	};
}

const FABWeaponSizeStats& ABEquipment::Size(EABWeaponSize InSize)
{
	return Sizes[FMath::Clamp(static_cast<int32>(InSize), 0, static_cast<int32>(EABWeaponSize::Count) - 1)];
}

const FABShieldStats& ABEquipment::Shield(EABShieldType Type)
{
	return Shields[static_cast<int32>(Type)];
}

const TCHAR* ABEquipment::HeadName(EABWeaponHead Head)
{
	switch (Head)
	{
	case EABWeaponHead::Sword: return TEXT("épée");
	case EABWeaponHead::Mace: return TEXT("masse");
	case EABWeaponHead::Axe: return TEXT("hache");
	default: return TEXT("simple");
	}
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

void ABEquipment::Outfit(const UABTroopData& Troop, FRandomStream& Rng, FABSoldier& S, FString& OutSummary)
{
	// 1. L'armure de chaque zone : moyenne de la troupe × qualité, puis un écart au hasard, zone par zone.
	//    Sous MinArmor la zone reste nue ; jamais au-delà de MaxArmor.
	const float Means[ABZoneCount] = { Troop.ArmorHead, Troop.ArmorTorso, Troop.ArmorArms, Troop.ArmorLegs };
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		float V = Means[Z] * Troop.ArmorQuality + Rng.FRandRange(-Troop.ArmorSpread, Troop.ArmorSpread);
		V = V < Troop.MinArmor ? 0.f : FMath::Min(V, MaxArmor);
		S.Armor[Z] = FMath::RoundToFloat(V);
		S.ArmorBase[Z] = S.Armor[Z];
	}
	const float TorsoArms = 0.5f * (S.Armor[static_cast<int32>(EABBodyZone::Torso)] + S.Armor[static_cast<int32>(EABBodyZone::Arms)]);

	// 2. L'arme. Plus il est armuré, plus il délaisse le bouclier pour une arme à deux mains ou d'hast ;
	//    la préférence de la troupe (choix du joueur au recrutement) pousse dans un sens.
	S.WeaponSize = EABWeaponSize::Short;
	S.WeaponHead = EABWeaponHead::Plain;
	float Sum = 0.f;
	TArray<float, TInlineAllocator<8>> Weights;
	for (const FABWeaponOption& Opt : Troop.WeaponOptions)
	{
		float W = FMath::Max(Opt.Weight, 0.f);
		if (!Size(Opt.Size).bShieldAllowed)
		{
			W *= 1.f + TorsoArms / Troop.HeavyArmorTwoHanded;
		}
		if (Troop.bHasWeaponPreference && Opt.Size == Troop.PreferredSize)
		{
			W *= Troop.PreferenceStrength;
		}
		Weights.Add(W);
		Sum += W;
	}
	if (Sum > 0.f)
	{
		float Roll = Rng.FRand() * Sum;
		for (int32 i = 0; i < Weights.Num(); ++i)
		{
			Roll -= Weights[i];
			if (Roll <= 0.f || i == Weights.Num() - 1)
			{
				S.WeaponSize = Troop.WeaponOptions[i].Size;
				S.WeaponHead = Troop.WeaponOptions[i].Head;
				break;
			}
		}
	}

	// 3. Le bouclier, seulement avec une arme courte ou à une main. Moins il est armuré, plus il en prend un.
	S.Shield = EABShieldType::None;
	if (Troop.ShieldType != EABShieldType::None && Size(S.WeaponSize).bShieldAllowed)
	{
		const float Chance = Troop.ShieldChance * (1.f - Troop.ShieldArmorAversion * TorsoArms / MaxArmor);
		if (Rng.FRand() < Chance)
		{
			S.Shield = Troop.ShieldType;
		}
	}
	S.ShieldSolidity = Shield(S.Shield).Solidity;

	// 4. Le pavois, porté dans le dos.
	S.bCarriesPavise = Rng.FRand() < Troop.PaviseChance;

	OutSummary = FString::Printf(TEXT("armure tête %.0f, torse %.0f, bras %.0f, jambes %.0f ; %s (%s)%s%s"),
		S.Armor[0], S.Armor[1], S.Armor[2], S.Armor[3],
		Size(S.WeaponSize).Name, HeadName(S.WeaponHead),
		S.Shield != EABShieldType::None ? *FString::Printf(TEXT(", %s"), Shield(S.Shield).Name) : TEXT(""),
		S.bCarriesPavise ? TEXT(", pavois") : TEXT(""));
}

float ABEquipment::Weight(const FABSoldier& S)
{
	float W = 0.f;
	for (int32 Z = 0; Z < ABZoneCount; ++Z)
	{
		W += S.Armor[Z];
	}
	W *= 0.1f;
	W += Shield(S.Shield).Weight;
	if (S.bCarriesPavise)
	{
		W += PaviseWeight;
	}
	return W;
}
