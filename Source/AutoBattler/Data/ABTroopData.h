#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Data/ABOrders.h"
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
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float Reach = 150.f;        // cm, portée de l'arme de mêlée
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float AttackInterval = 1.5f; // s entre deux coups
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float MeleeAttack = 5.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float MeleeDefense = 5.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float ShieldSize = 0.f;     // cm, demi-largeur du bouclier ; 0 = pas de bouclier
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float ChargeBonus = 0.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat") float AntiCavalry = 0.f;

	// Équipement (voir Data/ABEquipment.cpp pour le catalogue). L'arme principale est fournie à tous ;
	// le reste s'achète, soldat par soldat, avec un budget = EquipmentBudget ± BudgetSpread (en part du budget),
	// dans l'ordre d'EquipmentPriorities, deux pièces voisines s'inversant avec la chance PriorityShuffle.
	// Plus tard, le curseur « qualité du matériel » de la constitution d'armée réglera EquipmentBudget.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") FName MainWeapon = TEXT("Epee");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float EquipmentBudget = 50.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float BudgetSpread = 0.35f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") float PriorityShuffle = 0.25f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Équipement") TArray<FName> EquipmentPriorities;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float Range = 0.f;             // cm, distance maximale à laquelle il tente un tir ; 0 = pas de tir
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ProjectileSpeed = 5500.f; // cm/s au départ
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ProjectileMass = 0.07f;   // kg
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float AimSpread = 0.8f;         // degrés : écart type du cône de précision, au calme
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") float ReloadTime = 0.f;        // s
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tir") int32 Ammo = 0;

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
