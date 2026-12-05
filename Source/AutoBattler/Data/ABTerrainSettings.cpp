#include "Data/ABTerrainSettings.h"

UABTerrainSettings::UABTerrainSettings()
{
	auto Add = [this](const TCHAR* Name, float Speed, float Fatigue, float Spacing, FLinearColor Color, float SightBlock = 0.f, float ArrowStop = 0.f)
	{
		FABSoilType& Soil = Soils.AddDefaulted_GetRef();
		Soil.Name = Name;
		Soil.Speed = Speed;
		Soil.Fatigue = Fatigue;
		Soil.Spacing = Spacing;
		Soil.Color = Color;
		Soil.SightBlock = SightBlock;
		Soil.ArrowStop = ArrowStop;
	};
	// Valeurs de départ de la conception du terrain, à régler en jeu. Même ordre que EABSoil.
	Add(TEXT("Prairie"),		1.00f, 1.0f, 1.0f, FLinearColor(0.20f, 0.42f, 0.12f));
	Add(TEXT("Champ labouré"),	0.85f, 1.3f, 1.2f, FLinearColor(0.42f, 0.30f, 0.15f));
	Add(TEXT("Broussailles"),	0.75f, 1.4f, 1.4f, FLinearColor(0.30f, 0.38f, 0.10f));
	Add(TEXT("Boue"),			0.50f, 2.0f, 1.5f, FLinearColor(0.25f, 0.18f, 0.10f));
	Add(TEXT("Forêt claire"),	0.70f, 1.3f, 1.8f, FLinearColor(0.10f, 0.30f, 0.10f), 0.03f, 0.05f);
	Add(TEXT("Forêt dense"),	0.45f, 1.6f, 2.5f, FLinearColor(0.05f, 0.18f, 0.07f), 0.10f, 0.15f);
	Add(TEXT("Route"),			1.10f, 0.9f, 1.0f, FLinearColor(0.55f, 0.48f, 0.35f));
}

const FABSoilType& UABTerrainSettings::SoilOf(EABSoil Soil) const
{
	static const FABSoilType Fallback;
	return Soils.IsValidIndex(static_cast<int32>(Soil)) ? Soils[static_cast<int32>(Soil)] : Fallback;
}
