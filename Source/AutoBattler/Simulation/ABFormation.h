#pragma once

#include "CoreMinimal.h"
#include "Data/ABOrders.h"

// Calcule la place de chaque soldat dans le bloc, en coordonnées locales :
// +X = vers l'avant de l'escouade, Y = sur le côté, origine = centre du bloc.
namespace ABFormation
{
	// Nombre de soldats par rang pour une formation donnée.
	int32 FilesFor(EABFormation Formation, int32 Count, int32 BaseFiles);

	void ComputeSlots(EABFormation Formation, int32 Count, int32 BaseFiles, float Spacing, TArray<FVector2D>& OutSlots);

	// Demi-taille du rectangle occupé (X = profondeur / 2, Y = largeur / 2).
	FVector2D HalfExtent(EABFormation Formation, int32 Count, int32 BaseFiles, float Spacing);
}
