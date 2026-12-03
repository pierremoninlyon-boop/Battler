#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Data/ABOrders.h"
#include "Data/ABEquipment.h"
#include "ABTroopData.generated.h"

class UStaticMesh;

// Un type de troupe. Équivalent Unity : un ScriptableObject.
// Les distances sont en cm (unité d'Unreal), les vitesses en cm/s.
UCLASS(BlueprintType)
class AUTOBATTLER_API UABTroopData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identité") FText DisplayName;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identité") FGameplayTagContainer Tags;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identité") int32 PointCost = 100;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Effectif") int32 Soldiers = 20;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Effectif") int32 Files = 10;         // soldats par rang
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Effectif") float Spacing = 120.f;    // cm entre soldats

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float HitPoints = 100.f;     // points de vie
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float AttackInterval = 1.5f; // s entre deux coups
	// Chance qu'un coup porte = attaque / (attaque + défense). Ce qu'il fait ensuite dépend du score de blessure.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float MeleeAttack = 5.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float MeleeDefense = 5.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float ChargeBonus = 0.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float AntiCavalry = 0.f;

	// ---------- Équipement (document « Équipement, armure et coups ») ----------
	// Armure moyenne de la troupe par zone (0 à 75). Chaque soldat tire la sienne : moyenne × ArmorQuality ± ArmorSpread,
	// zone par zone ; sous MinArmor la zone reste nue. Plus tard, le curseur « qualité du matériel » réglera ArmorQuality.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorHead = 30.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorTorso = 30.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorArms = 15.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorLegs = 10.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorQuality = 1.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ArmorSpread = 15.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float MinArmor = 10.f;
	// Les armes que ses soldats peuvent prendre, avec leur poids dans le tirage. Les armes sans bouclier possible
	// (deux mains, hast, lance) voient leur poids × (1 + armure moyenne torse-bras / HeavyArmorTwoHanded) :
	// plus un soldat est armuré, plus il délaisse le bouclier.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") TArray<FABWeaponOption> WeaponOptions;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float HeavyArmorTwoHanded = 40.f;
	// Préférence du joueur au recrutement (« plutôt hast ») : le poids de cette taille × PreferenceStrength.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") bool bHasWeaponPreference = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") EABWeaponSize PreferredSize = EABWeaponSize::OneHand;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float PreferenceStrength = 3.f;
	// Bouclier (avec une arme courte ou à une main seulement) : chance = ShieldChance × (1 − X × armure torse-bras / 75).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") EABShieldType ShieldType = EABShieldType::None;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ShieldChance = 1.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float ShieldArmorAversion = 0.6f;
	// Arme secondaire (lanciers) : ce qu'il sort quand l'ennemi a passé sa pointe. Vide : une dague.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") TArray<FABWeaponOption> SidearmOptions;
	// Chance qu'un soldat porte un pavois (surtout pour les tireurs).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float PaviseChance = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float Range = 0.f;             // cm, distance maximale à laquelle il tente un tir ; 0 = pas de tir
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ProjectileSpeed = 5500.f; // cm/s au départ
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ProjectileMass = 0.07f;   // kg
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float AimSpread = 0.8f;         // degrés : écart type du cône de précision, au calme
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ReloadTime = 0.f;        // s
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") int32 Ammo = 0;

	// Monté : il se comporte en cavalier (chasse, charge, dégage, refuse les lances plantées).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mouvement") bool bMounted = false;
	// Lanciers : déployés près d'archers, ils les protègent au lieu d'avancer.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mouvement") bool bGuardsArchers = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mouvement") float WalkSpeed = 150.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mouvement") float RunSpeed = 350.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Moral") float BaseMorale = 60.f;     // sur 100
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Moral") float BaseExperience = 0.4f; // 0 = recrue, 1 = vétéran

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Vue") float VisionRange = 6000.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ordres") FABOrders DefaultOrders;

	// Visuel du premier jalon : une forme simple par soldat.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visuel") TObjectPtr<UStaticMesh> SoldierMesh;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visuel") FVector SoldierScale = FVector(0.5f, 0.5f, 1.7f);
};
