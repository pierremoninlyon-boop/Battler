#pragma once

#include "CoreMinimal.h"

class UABTroopData;
class UABArmyPreset;

// Contenu de démonstration créé en code, pour pouvoir lancer une bataille
// sans avoir encore créé d'assets dans l'éditeur. Les valeurs sont celles
// proposées dans le guide (étape 2), à corriger.
namespace ABDefaultContent
{
	UABTroopData* MakeArcher(UObject* Outer);
	UABTroopData* MakeManAtArms(UObject* Outer);
	UABTroopData* MakeSpearman(UObject* Outer);
	UABTroopData* MakeLightCavalry(UObject* Outer);

	// Une armée de démonstration : 10 hommes d'armes et 10 archers (premier test des soldats individuels).
	UABArmyPreset* MakeDemoArmy(UObject* Outer);
}
