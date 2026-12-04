#include "Simulation/ABTerrain.h"
#include "AutoBattler.h"
#include "Game/ABDeploymentZone.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

// =====================================================================
// Bruit déterministe : que des entiers et des flottants simples, aucune source de hasard du moteur.
// La même graine redonne la même carte.
// =====================================================================

namespace
{
	uint32 HashCell(int32 X, int32 Y, uint32 Seed)
	{
		uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + Seed * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	float Rand01(int32 X, int32 Y, uint32 Seed)
	{
		return static_cast<float>(HashCell(X, Y, Seed) & 0xFFFFFFu) / 16777216.f;
	}

	float Fade(float T)
	{
		return T * T * (3.f - 2.f * T);
	}

	// Bruit de valeur lisse, entre 0 et 1.
	float ValueNoise(float X, float Y, uint32 Seed)
	{
		const int32 X0 = FMath::FloorToInt(X);
		const int32 Y0 = FMath::FloorToInt(Y);
		const float Sx = Fade(X - X0);
		const float Sy = Fade(Y - Y0);
		const float A = Rand01(X0, Y0, Seed);
		const float B = Rand01(X0 + 1, Y0, Seed);
		const float C = Rand01(X0, Y0 + 1, Seed);
		const float D = Rand01(X0 + 1, Y0 + 1, Seed);
		return FMath::Lerp(FMath::Lerp(A, B, Sx), FMath::Lerp(C, D, Sx), Sy);
	}

	// Trois couches de bruit de plus en plus fines, ramenées entre 0 et 1.
	float Fbm(float X, float Y, uint32 Seed)
	{
		float Sum = 0.f, Amp = 1.f, Norm = 0.f, Freq = 1.f;
		for (int32 i = 0; i < 3; ++i)
		{
			Sum += Amp * ValueNoise(X * Freq + 17.f * i, Y * Freq + 31.f * i, Seed + static_cast<uint32>(i) * 131u);
			Norm += Amp;
			Amp *= 0.5f;
			Freq *= 2.f;
		}
		return Sum / Norm;
	}

	// Une zone de déploiement : un rectangle orienté qui reste plat.
	struct FFlatRect
	{
		FTransform ToLocal;
		FVector2D Half;
	};
}

// =====================================================================
// Image 3D
// =====================================================================

AABTerrainMesh::AABTerrainMesh()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	RootComponent = Mesh;
}

// =====================================================================
// Génération
// =====================================================================

void UABTerrainSubsystem::Clear()
{
	Cells.Reset();
	Width = 0;
	Height = 0;
	if (IsValid(MeshActor))
	{
		MeshActor->Destroy();
	}
	MeshActor = nullptr;
}

void UABTerrainSubsystem::Generate(int32 Seed, const UABTerrainSettings* InSettings, const TArray<const AABDeploymentZone*>& Zones, float RefZ)
{
	if (!InSettings)
	{
		if (!DefaultSettings)
		{
			DefaultSettings = NewObject<UABTerrainSettings>(this);
		}
		InSettings = DefaultSettings;
	}
	Settings = InSettings;
	ReferenceZ = RefZ;

	// La carte est un carré centré sur les zones, assez grand pour les contenir.
	FVector2D Min(0.f, 0.f), Max(0.f, 0.f);
	TArray<FFlatRect> Flats;
	bool bFirst = true;
	for (const AABDeploymentZone* Zone : Zones)
	{
		if (!Zone || !Zone->Area)
		{
			continue;
		}
		const FVector Extent = Zone->Area->GetScaledBoxExtent();
		const FTransform Placement(Zone->GetActorRotation(), Zone->GetActorLocation());
		FFlatRect& Flat = Flats.AddDefaulted_GetRef();
		Flat.ToLocal = Placement.Inverse();
		Flat.Half = FVector2D(Extent.X, Extent.Y);
		for (int32 c = 0; c < 4; ++c)
		{
			const FVector Corner = Placement.TransformPosition(FVector((c & 1) ? Extent.X : -Extent.X, (c & 2) ? Extent.Y : -Extent.Y, 0.f));
			if (bFirst)
			{
				Min = Max = FVector2D(Corner.X, Corner.Y);
				bFirst = false;
			}
			Min.X = FMath::Min(Min.X, Corner.X); Min.Y = FMath::Min(Min.Y, Corner.Y);
			Max.X = FMath::Max(Max.X, Corner.X); Max.Y = FMath::Max(Max.Y, Corner.Y);
		}
	}
	const FVector2D Center = (Min + Max) * 0.5f;
	const float Side = FMath::Max(Settings->MapSide, FMath::Max(Max.X - Min.X, Max.Y - Min.Y) + 2.f * Settings->MapMargin);
	const int32 N = FMath::Max(2, FMath::CeilToInt(Side / CellSize));
	Width = N;
	Height = N;
	Origin = Center - FVector2D(N, N) * CellSize * 0.5f;
	Cells.Reset();
	Cells.SetNum(N * N);

	const uint32 Base = static_cast<uint32>(Seed) * 2654435761u;
	const uint32 HeightSeed = Base + 11u;
	const uint32 SoilSeed = Base + 23u;
	const uint32 MudSeed = Base + 37u;
	const float Share = FMath::Lerp(Settings->MinReliefShare, 1.f, Rand01(Seed, 5, Base));	// plaine ou pays accidenté
	const float Amplitude = Settings->HillHeight * Share;
	const float HillWave = FMath::Max(Settings->HillWavelength, 100.f);
	const float SoilWave = FMath::Max(Settings->SoilWavelength, 100.f);

	// 1. Relief : un bruit doux, aplati autour des zones de déploiement.
	TArray<float> Flatness;	// 0 = dans une zone (plat et dégagé), 1 = libre
	Flatness.SetNum(N * N);
	for (int32 j = 0; j < N; ++j)
	{
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D P = Origin + FVector2D(i + 0.5f, j + 0.5f) * CellSize;
			float Free = 1.f;
			for (const FFlatRect& Flat : Flats)
			{
				const FVector Local = Flat.ToLocal.TransformPosition(FVector(P.X, P.Y, 0.f));
				const float Dx = FMath::Max(FMath::Abs(Local.X) - Flat.Half.X, 0.f);
				const float Dy = FMath::Max(FMath::Abs(Local.Y) - Flat.Half.Y, 0.f);
				const float D = FMath::Sqrt(Dx * Dx + Dy * Dy);
				Free = FMath::Min(Free, Fade(FMath::Clamp(D / FMath::Max(Settings->FlatBlend, 1.f), 0.f, 1.f)));
			}
			Flatness[i + j * N] = Free;
			const float Noise = Fbm(P.X / HillWave, P.Y / HillWave, HeightSeed);
			const float Hill = FMath::Pow(FMath::Clamp((Noise - 0.35f) / 0.45f, 0.f, 1.f), 1.3f);
			Cells[i + j * N].Height = static_cast<int16>(FMath::RoundToInt(Amplitude * Hill * Free));
		}
	}

	// 2. Sols : un second bruit répartit prairie, champs, broussailles et forêt ; la boue se met dans les creux.
	auto HeightAtCell = [&](int32 i, int32 j) -> float
	{
		return Cells[FMath::Clamp(i, 0, N - 1) + FMath::Clamp(j, 0, N - 1) * N].Height;
	};
	for (int32 j = 0; j < N; ++j)
	{
		for (int32 i = 0; i < N; ++i)
		{
			FABTerrainCell& Cell = Cells[i + j * N];
			const FVector2D P = Origin + FVector2D(i + 0.5f, j + 0.5f) * CellSize;
			const float Gx = (HeightAtCell(i + 1, j) - HeightAtCell(i - 1, j)) / (2.f * CellSize);
			const float Gy = (HeightAtCell(i, j + 1) - HeightAtCell(i, j - 1)) / (2.f * CellSize);
			const float Slope = FMath::Sqrt(Gx * Gx + Gy * Gy);
			const float Noise = Fbm(P.X / SoilWave, P.Y / SoilWave, SoilSeed);
			EABSoil Soil = EABSoil::Prairie;
			if (Flatness[i + j * N] > 0.5f)
			{
				const bool bGentle = Slope <= Settings->MaxFieldSlope;
				if (Noise > Settings->DenseForestAbove) { Soil = EABSoil::DenseForest; }
				else if (Noise > Settings->LightForestAbove) { Soil = EABSoil::LightForest; }
				else if (Noise > Settings->ScrubAbove) { Soil = bGentle ? EABSoil::Scrub : EABSoil::Prairie; }
				else if (Noise > Settings->FieldAbove) { Soil = bGentle ? EABSoil::Field : EABSoil::Prairie; }
				if ((Soil == EABSoil::Prairie || Soil == EABSoil::Field) && Cell.Height < Amplitude * Settings->MudLowShare
					&& Fbm(P.X / SoilWave * 2.f, P.Y / SoilWave * 2.f, MudSeed) > Settings->MudNoise)
				{
					Soil = EABSoil::Mud;
				}
			}
			Cell.Soil = static_cast<uint8>(Soil);
		}
	}

	UE_LOG(LogAutoBattler, Log, TEXT("Terrain généré : graine %d, %d × %d cases, relief jusqu'à %.0f m"), Seed, N, N, Amplitude / 100.f);
	BuildMesh(Zones);
}

// =====================================================================
// Lecture
// =====================================================================

float UABTerrainSubsystem::GetHeight(const FVector2D& P) const
{
	if (Width <= 0)
	{
		return 0.f;
	}
	// Les hauteurs sont celles des centres de cases : on interpole entre quatre centres.
	const float Fx = FMath::Clamp((P.X - Origin.X) / CellSize - 0.5f, 0.f, Width - 1.001f);
	const float Fy = FMath::Clamp((P.Y - Origin.Y) / CellSize - 0.5f, 0.f, Height - 1.001f);
	const int32 X0 = static_cast<int32>(Fx);
	const int32 Y0 = static_cast<int32>(Fy);
	const float Tx = Fx - X0;
	const float Ty = Fy - Y0;
	const float H00 = Cells[X0 + Y0 * Width].Height;
	const float H10 = Cells[X0 + 1 + Y0 * Width].Height;
	const float H01 = Cells[X0 + (Y0 + 1) * Width].Height;
	const float H11 = Cells[X0 + 1 + (Y0 + 1) * Width].Height;
	return FMath::Lerp(FMath::Lerp(H00, H10, Tx), FMath::Lerp(H01, H11, Tx), Ty);
}

float UABTerrainSubsystem::GetSlope(const FVector2D& P, const FVector2D& Dir, float Distance) const
{
	if (Width <= 0 || Distance <= 0.f)
	{
		return 0.f;
	}
	return (GetHeight(P + Dir * Distance) - GetHeight(P)) / Distance;
}

const FABTerrainCell* UABTerrainSubsystem::GetCell(const FVector2D& P) const
{
	if (Width <= 0)
	{
		return nullptr;
	}
	const int32 I = FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / CellSize), 0, Width - 1);
	const int32 J = FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / CellSize), 0, Height - 1);
	return &Cells[I + J * Width];
}

const FABSoilType& UABTerrainSubsystem::GetSoilType(const FVector2D& P) const
{
	static const FABSoilType Plain;
	const FABTerrainCell* Cell = GetCell(P);
	if (!Cell || !Settings)
	{
		return Plain;
	}
	return Settings->SoilOf(static_cast<EABSoil>(Cell->Soil));
}

// =====================================================================
// Sol 3D
// =====================================================================

void UABTerrainSubsystem::BuildMesh(const TArray<const AABDeploymentZone*>& Zones)
{
	if (IsValid(MeshActor))
	{
		MeshActor->Destroy();
		MeshActor = nullptr;
	}
	UWorld* World = GetWorld();
	if (!World || Width <= 0)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MeshActor = World->SpawnActor<AABTerrainMesh>(AABTerrainMesh::StaticClass(), FTransform::Identity, Params);
	if (!MeshActor)
	{
		return;
	}

	// Un carré de maillage par case (ou par bloc de cases sur les grandes cartes). Chaque triangle a ses propres
	// sommets : l'ombrage est plat, ce qui donne le style low poly et se calcule une fois pour toutes dans la couleur.
	const int32 Step = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Width) / FMath::Max(Settings->MaxMeshQuads, 8)));
	const FVector Sun = Settings->SunDirection.GetSafeNormal();
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	auto CornerAt = [&](int32 i, int32 j)
	{
		const FVector2D P = Origin + FVector2D(i, j) * CellSize;
		return FVector(P.X, P.Y, ReferenceZ + GetHeight(P));
	};
	auto AddTriangle = [&](FVector A, FVector B, FVector C, const FLinearColor& Soil)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (N.Z < 0.f)	// le côté visible est celui qui regarde en haut
		{
			Swap(B, C);
			N = -N;
		}
		const float Light = 0.45f + 0.55f * FMath::Max(0.f, static_cast<float>(FVector::DotProduct(N, Sun)));
		const FLinearColor Color(Soil.R * Light, Soil.G * Light, Soil.B * Light, 1.f);
		const int32 Base = Vertices.Num();
		Vertices.Add(A); Vertices.Add(B); Vertices.Add(C);
		for (int32 k = 0; k < 3; ++k)
		{
			Normals.Add(N);
			UVs.Add(FVector2D::ZeroVector);
			Colors.Add(Color);
		}
		Triangles.Add(Base); Triangles.Add(Base + 1); Triangles.Add(Base + 2);
	};

	for (int32 j = 0; j < Height; j += Step)
	{
		for (int32 i = 0; i < Width; i += Step)
		{
			const int32 I1 = FMath::Min(i + Step, Width);
			const int32 J1 = FMath::Min(j + Step, Height);
			const FVector A = CornerAt(i, j);
			const FVector B = CornerAt(I1, j);
			const FVector C = CornerAt(I1, J1);
			const FVector D = CornerAt(i, J1);
			const FVector2D MidCell = Origin + FVector2D((i + I1) * 0.5f, (j + J1) * 0.5f) * CellSize;
			const FLinearColor Soil = GetSoilType(MidCell).Color;
			AddTriangle(A, B, C, Soil);
			AddTriangle(A, C, D, Soil);
		}
	}

	UProceduralMeshComponent* Mesh = MeshActor->Mesh;
	Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ false);
	if (!VertexColorMaterial)
	{
		VertexColorMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	}
	if (VertexColorMaterial)
	{
		Mesh->SetMaterial(0, VertexColorMaterial);
	}
	Mesh->SetCastShadow(false);
}
