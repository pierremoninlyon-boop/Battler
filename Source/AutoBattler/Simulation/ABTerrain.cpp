#include "Simulation/ABTerrain.h"
#include "AutoBattler.h"
#include "Game/ABDeploymentZone.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "ProceduralMeshComponent.h"
#include "Algo/Reverse.h"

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

	// Les arbres : un tronc et une cime par arbre, en instances groupées (un seul appel de rendu chacun).
	auto MakeTrees = [this](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* Comp = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Comp->SetupAttachment(Mesh);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCanEverAffectNavigation(false);
		return Comp;
	};
	Trunks = MakeTrees(TEXT("Trunks"));
	Crowns = MakeTrees(TEXT("Crowns"));
}

// =====================================================================
// Génération
// =====================================================================

void UABTerrainSubsystem::Clear()
{
	Cells.Reset();
	RoadPaths.Reset();
	Trees.Reset();
	TreeStart.Reset();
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
	RoadPaths.Reset();
	Width = N;
	Height = N;
	Origin = Center - FVector2D(N, N) * CellSize * 0.5f;
	Cells.Reset();
	Cells.SetNum(N * N);

	const uint32 Base = static_cast<uint32>(Seed) * 2654435761u;
	const uint32 HeightSeed = Base + 11u;
	const uint32 SoilSeed = Base + 23u;
	const uint32 MudSeed = Base + 37u;
	const uint32 TerraceSeed = Base + 53u;
	const uint32 RoughSeed = Base + 71u;
	const float Share = FMath::Lerp(Settings->MinReliefShare, 1.f, Rand01(Seed, 5, Base));	// plaine ou pays accidenté
	const float Amplitude = Settings->HillHeight * Share;
	// Tout le terrain est soulevé pour que ses vallées restent au-dessus du sol plat éventuel du niveau (sinon les deux se superposent et scintillent).
	ReferenceZ = RefZ + Amplitude + Settings->TerraceLevels * Settings->TerraceStep * 0.5f + Settings->RoughHeight + 30.f;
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
			// Collines (positif) et vallées (négatif) autour du niveau des zones de déploiement.
			const float Centered = FMath::Clamp((Noise - 0.5f) / 0.2f, -1.f, 1.f);
			float Hill = FMath::Sign(Centered) * FMath::Pow(FMath::Abs(Centered), 1.2f);
			// Crêtes et ravins : bruit « en arête » (1 − |2n − 1|), mélangé aux collines douces.
			const float Ridge = 1.f - FMath::Abs(2.f * Fbm(P.X / HillWave, P.Y / HillWave, HeightSeed + 77u) - 1.f);
			const float RidgeHill = FMath::Clamp((Ridge - 0.7f) / 0.25f, -1.f, 1.f);
			Hill = FMath::Lerp(Hill, RidgeHill, Settings->RidgeShare);
			float H = Amplitude * Hill;
			// Plateaux séparés par des falaises : un bruit lent découpé en marches, la marche se fait sur une bande étroite.
			if (Settings->TerraceLevels > 0 && Settings->TerraceStep > 0.f)
			{
				const float Wave = FMath::Max(Settings->TerraceWavelength, 100.f);
				const float Level = Fbm(P.X / Wave, P.Y / Wave, TerraceSeed) * Settings->TerraceLevels * 1.6f;	// 1,6 : le bruit se tient surtout au milieu
				const float Whole = FMath::FloorToFloat(Level);
				const float Frac = Level - Whole;
				const float Edge = FMath::Clamp((Frac - (1.f - Settings->TerraceSharpness)) / Settings->TerraceSharpness, 0.f, 1.f);
				const float Stepped = FMath::Clamp(Whole + Fade(Edge), 0.f, static_cast<float>(Settings->TerraceLevels));
				H += (Stepped - Settings->TerraceLevels * 0.5f) * Settings->TerraceStep;
			}
			// Petites bosses.
			const float RoughWave = FMath::Max(Settings->RoughWavelength, 100.f);
			H += (Fbm(P.X / RoughWave, P.Y / RoughWave, RoughSeed) - 0.5f) * 2.f * Settings->RoughHeight;
			Cells[i + j * N].Height = static_cast<int16>(FMath::RoundToInt(H * Free));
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
			if (Flatness[i + j * N] > 0.5f && Slope < Settings->CliffSlope * 0.7f)
			{
				const bool bGentle = Slope <= Settings->MaxFieldSlope;
				if (Noise > Settings->DenseForestAbove) { Soil = EABSoil::DenseForest; }
				else if (Noise > Settings->LightForestAbove) { Soil = EABSoil::LightForest; }
				else if (Noise > Settings->ScrubAbove) { Soil = bGentle ? EABSoil::Scrub : EABSoil::Prairie; }
				else if (Noise > Settings->FieldAbove) { Soil = bGentle ? EABSoil::Field : EABSoil::Prairie; }
				if ((Soil == EABSoil::Prairie || Soil == EABSoil::Field) && Cell.Height < -Amplitude * Settings->MudLowShare
					&& Fbm(P.X / SoilWave * 2.f, P.Y / SoilWave * 2.f, MudSeed) > Settings->MudNoise)
				{
					Soil = EABSoil::Mud;
				}
			}
			Cell.Soil = static_cast<uint8>(Soil);
		}
	}

	// 2b. Routes : un chemin de pente douce entre les zones de déploiement (A* sur la grille), puis le sol est
	// aplani le long du chemin (pente limitée), avec des talus de chaque côté. Les routes percent donc les falaises.
	if (Settings->bRoads && Flats.Num() >= 2)
	{
		auto CellIndexOf = [&](const FVector2D& P)
		{
			return FMath::Clamp(FMath::FloorToInt((P.X - Origin.X) / CellSize), 0, N - 1) + FMath::Clamp(FMath::FloorToInt((P.Y - Origin.Y) / CellSize), 0, N - 1) * N;
		};
		TArray<float> RoadHeight;	// hauteur imposée par la route
		TArray<float> RoadWeight;	// 0 = pas de route, 1 = sur la route
		RoadHeight.Init(0.f, N * N);
		RoadWeight.Init(0.f, N * N);
		const FVector Hub3 = Flats[0].ToLocal.Inverse().GetLocation();
		for (int32 f = 1; f < Flats.Num(); ++f)
		{
			const FVector End3 = Flats[f].ToLocal.Inverse().GetLocation();
			const int32 Start = CellIndexOf(FVector2D(Hub3.X, Hub3.Y));
			const int32 Goal = CellIndexOf(FVector2D(End3.X, End3.Y));
			// A* : coût = distance × (1 + pénalité de pente) + forêt ; les falaises sont presque interdites.
			TArray<float> Cost;
			TArray<int32> From;
			TArray<uint8> Closed;
			Cost.Init(MAX_flt, N * N);
			From.Init(INDEX_NONE, N * N);
			Closed.Init(0, N * N);
			TArray<TPair<float, int32>> Open;
			auto Heuristic = [&](int32 K)
			{
				return FVector2D::Distance(FVector2D(K % N, K / N), FVector2D(Goal % N, Goal / N));
			};
			Cost[Start] = 0.f;
			Open.HeapPush(TPair<float, int32>(Heuristic(Start), Start), [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
			while (Open.Num() > 0)
			{
				TPair<float, int32> Top;
				Open.HeapPop(Top, [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; }, EAllowShrinking::No);
				const int32 K = Top.Value;
				if (Closed[K]) { continue; }
				Closed[K] = 1;
				if (K == Goal) { break; }
				const int32 Ki = K % N, Kj = K / N;
				for (int32 dj = -1; dj <= 1; ++dj)
				{
					for (int32 di = -1; di <= 1; ++di)
					{
						const int32 Ni = Ki + di, Nj = Kj + dj;
						if ((di == 0 && dj == 0) || Ni < 0 || Nj < 0 || Ni >= N || Nj >= N) { continue; }
						const int32 NK = Ni + Nj * N;
						if (Closed[NK]) { continue; }
						const float Dist = (di != 0 && dj != 0) ? 1.4142f : 1.f;
						const float Grade = FMath::Abs(static_cast<float>(Cells[NK].Height - Cells[K].Height)) / (Dist * CellSize);
						float StepCost = Dist * (1.f + Settings->RoadSlopePenalty * Grade);
						if (Grade > Settings->CliffSlope * 0.8f) { StepCost += 50.f; }
						const uint8 NSoil = Cells[NK].Soil;
						if (NSoil == static_cast<uint8>(EABSoil::DenseForest)) { StepCost += 0.6f; }
						else if (NSoil == static_cast<uint8>(EABSoil::LightForest)) { StepCost += 0.25f; }
						else if (NSoil == static_cast<uint8>(EABSoil::Mud)) { StepCost += 0.4f; }
						const float NewCost = Cost[K] + StepCost;
						if (NewCost < Cost[NK])
						{
							Cost[NK] = NewCost;
							From[NK] = K;
							Open.HeapPush(TPair<float, int32>(NewCost + Heuristic(NK), NK), [](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
						}
					}
				}
			}
			if (From[Goal] == INDEX_NONE && Goal != Start) { continue; }
			// Le chemin, du départ à l'arrivée.
			TArray<int32> Path;
			for (int32 K = Goal; K != INDEX_NONE; K = From[K]) { Path.Add(K); }
			Algo::Reverse(Path);
			TArray<FVector2D>& Stored = RoadPaths.AddDefaulted_GetRef();
			for (int32 K : Path) { Stored.Add(Origin + FVector2D(K % N + 0.5f, K / N + 0.5f) * CellSize); }
			// Profil de hauteur : lissé puis pente limitée (aller, retour, aller).
			TArray<float> Profile;
			for (int32 K : Path) { Profile.Add(Cells[K].Height); }
			TArray<float> Smooth = Profile;
			for (int32 Pass = 0; Pass < 4; ++Pass)
			{
				for (int32 q = 1; q < Profile.Num() - 1; ++q) { Smooth[q] = (Profile[q - 1] + Profile[q] * 2.f + Profile[q + 1]) * 0.25f; }
				Profile = Smooth;
			}
			const float MaxStep = Settings->RoadMaxSlope * CellSize;
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				for (int32 q = 1; q < Profile.Num(); ++q) { Profile[q] = FMath::Clamp(Profile[q], Profile[q - 1] - MaxStep, Profile[q - 1] + MaxStep); }
				for (int32 q = Profile.Num() - 2; q >= 0; --q) { Profile[q] = FMath::Clamp(Profile[q], Profile[q + 1] - MaxStep, Profile[q + 1] + MaxStep); }
			}
			// Talus : autour de chaque case du chemin, la hauteur est ramenée vers celle de la route.
			const float Radius = Settings->RoadBlendCells;
			const int32 R = FMath::CeilToInt(Radius);
			for (int32 q = 0; q < Path.Num(); ++q)
			{
				const int32 Pi = Path[q] % N, Pj = Path[q] / N;
				for (int32 dj = -R; dj <= R; ++dj)
				{
					for (int32 di = -R; di <= R; ++di)
					{
						const int32 Ni = Pi + di, Nj = Pj + dj;
						if (Ni < 0 || Nj < 0 || Ni >= N || Nj >= N) { continue; }
						const float D = FMath::Sqrt(static_cast<float>(di * di + dj * dj));
						if (D > Radius) { continue; }
						const float W = Fade(1.f - D / (Radius + 0.001f));
						const int32 NK = Ni + Nj * N;
						if (W > RoadWeight[NK])
						{
							RoadWeight[NK] = W;
							RoadHeight[NK] = Profile[q];
						}
						if (D <= Settings->RoadHalfWidthCells)
						{
							Cells[NK].Soil = static_cast<uint8>(EABSoil::Road);
						}
					}
				}
			}
		}
		for (int32 K = 0; K < N * N; ++K)
		{
			if (RoadWeight[K] > 0.f)
			{
				Cells[K].Height = static_cast<int16>(FMath::RoundToInt(FMath::Lerp(static_cast<float>(Cells[K].Height), RoadHeight[K], RoadWeight[K])));
			}
		}
	}

	UE_LOG(LogAutoBattler, Log, TEXT("Terrain généré : graine %d, %d × %d cases, relief jusqu'à %.0f m"), Seed, N, N, Amplitude / 100.f);
	// 3. Arbres : en forêt seulement, tirés case par case (même graine, mêmes arbres).
	Trees.Reset();
	TreeStart.SetNum(N * N + 1);
	for (int32 k = 0; k < N * N; ++k)
	{
		TreeStart[k] = Trees.Num();
		const EABSoil Soil = static_cast<EABSoil>(Cells[k].Soil);
		const float PerCell = Soil == EABSoil::DenseForest ? Settings->DenseTreesPerCell : (Soil == EABSoil::LightForest ? Settings->LightTreesPerCell : 0.f);
		if (PerCell <= 0.f)
		{
			continue;
		}
		const int32 I = k % N;
		const int32 J = k / N;
		const int32 Count = FMath::FloorToInt(PerCell) + (Rand01(I, J, Base + 71u) < FMath::Frac(PerCell) ? 1 : 0);
		for (int32 t = 0; t < Count; ++t)
		{
			FABTree Tree;
			Tree.Pos = Origin + FVector2D(I + Rand01(I * 7 + t, J, Base + 83u), J + Rand01(I, J * 7 + t, Base + 97u)) * CellSize;
			Tree.Scale = 0.75f + 0.5f * Rand01(I + t * 131, J, Base + 101u);
			Trees.Add(Tree);
		}
	}
	TreeStart[N * N] = Trees.Num();

	UE_LOG(LogAutoBattler, Log, TEXT("Terrain : %d arbres"), Trees.Num());
	BuildMesh();
	BuildTrees();
}

bool UABTerrainSubsystem::IsForest(const FVector2D& P) const
{
	const FABTerrainCell* Cell = GetCell(P);
	return Cell && (Cell->Soil == static_cast<uint8>(EABSoil::LightForest) || Cell->Soil == static_cast<uint8>(EABSoil::DenseForest));
}

FVector2D UABTerrainSubsystem::PushOutOfTrees(const FVector2D& P, float Radius) const
{
	if (Width <= 0 || Trees.Num() == 0)
	{
		return P;
	}
	const int32 I0 = FMath::FloorToInt((P.X - Origin.X) / CellSize);
	const int32 J0 = FMath::FloorToInt((P.Y - Origin.Y) / CellSize);
	FVector2D Out = P;
	for (int32 J = FMath::Max(J0 - 1, 0); J <= FMath::Min(J0 + 1, Height - 1); ++J)
	{
		for (int32 I = FMath::Max(I0 - 1, 0); I <= FMath::Min(I0 + 1, Width - 1); ++I)
		{
			const int32 K = I + J * Width;
			for (int32 t = TreeStart[K]; t < TreeStart[K + 1]; ++t)
			{
				const FVector2D Away = Out - Trees[t].Pos;
				const float D = Away.Size();
				const float R = Radius * Trees[t].Scale;
				if (D < R)
				{
					// Pile sur le tronc : on choisit un côté fixe plutôt qu'une direction indéfinie.
					Out = Trees[t].Pos + (D > 0.01f ? Away / D : FVector2D(1.f, 0.f)) * R;
				}
			}
		}
	}
	return Out;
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
// Image 3D
// =====================================================================

void UABTerrainSubsystem::BuildMesh()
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
	if (!BaseMaterial)
	{
		// Le matériau de base des formes du moteur a un paramètre « Color » ; il est éclairé comme le reste de la scène.
		BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}

	UMaterialInterface* GroundMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	// Une section par type de sol ; la couleur et l'ombrage sont dans les sommets. Un carré de maillage par case (ou par bloc de cases
	// sur les grandes cartes) ; chaque triangle a ses propres sommets : ombrage plat, style low poly.
	const int32 SoilCount = static_cast<int32>(EABSoil::Count);
	const int32 Step = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Width) / FMath::Max(Settings->MaxMeshQuads, 8)));
	struct FSection
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
	};
	TArray<FSection> Sections;
	Sections.SetNum(SoilCount);

	auto CornerAt = [&](int32 i, int32 j)
	{
		const FVector2D P = Origin + FVector2D(i, j) * CellSize;
		return FVector(P.X, P.Y, ReferenceZ + GetHeight(P));
	};
	const FVector Sun = Settings->SunDirection.GetSafeNormal();
	const FLinearColor RockColor = Settings->RockColor;
	// Normale verticale en dessous de laquelle la pente est une falaise : cos(atan(CliffSlope)).
	const float RockNormalZ = 1.f / FMath::Sqrt(1.f + FMath::Square(Settings->CliffSlope * 0.8f));
	auto AddTriangle = [&Sun, &RockColor, RockNormalZ](FSection& Section, FVector A, FVector B, FVector C, const FLinearColor& Soil)
	{
		FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (N.Z < 0.f)	// le côté visible est celui qui regarde en haut
		{
			Swap(B, C);
			N = -N;
		}
		const int32 Base = Section.Vertices.Num();
		Section.Vertices.Add(A); Section.Vertices.Add(B); Section.Vertices.Add(C);
		for (int32 k = 0; k < 3; ++k)
		{
			Section.Normals.Add(N);
			Section.UVs.Add(FVector2D::ZeroVector);
			const float Light = 0.4f * (0.45f + 0.55f * FMath::Max(0.f, static_cast<float>(FVector::DotProduct(N, Sun))));
			const float Rock = FMath::Clamp((RockNormalZ - N.Z) / 0.15f, 0.f, 1.f);
			const FLinearColor Tint = FMath::Lerp(Soil, RockColor, Rock);
			Section.Colors.Add(FLinearColor(Tint.R * Light, Tint.G * Light, Tint.B * Light, 1.f));
		}
		Section.Triangles.Add(Base); Section.Triangles.Add(Base + 1); Section.Triangles.Add(Base + 2);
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
			const FABTerrainCell* Cell = GetCell(MidCell);
			const FLinearColor SoilColor = Settings->SoilOf(static_cast<EABSoil>(Cell ? Cell->Soil : 0)).Color;
			FSection& Section = Sections[FMath::Clamp<int32>(Cell ? Cell->Soil : 0, 0, SoilCount - 1)];
			// On coupe le carré selon sa diagonale la plus plate (les triangles suivent mieux le relief).
			if (FMath::Abs(A.Z - C.Z) <= FMath::Abs(B.Z - D.Z))
			{
				AddTriangle(Section, A, B, C, SoilColor);
				AddTriangle(Section, A, C, D, SoilColor);
			}
			else
			{
				AddTriangle(Section, A, B, D, SoilColor);
				AddTriangle(Section, B, C, D, SoilColor);
			}
		}
	}

	UProceduralMeshComponent* Mesh = MeshActor->Mesh;
	TArray<FProcMeshTangent> NoTangents;
	for (int32 s = 0; s < SoilCount; ++s)
	{
		if (Sections[s].Vertices.Num() == 0)
		{
			continue;
		}
		Mesh->CreateMeshSection_LinearColor(s, Sections[s].Vertices, Sections[s].Triangles, Sections[s].Normals, Sections[s].UVs, Sections[s].Colors, NoTangents, /*bCreateCollision*/ false);
		if (GroundMaterial)
		{
			Mesh->SetMaterial(s, GroundMaterial);
		}
	}
}

void UABTerrainSubsystem::BuildTrees()
{
	if (!IsValid(MeshActor) || Trees.Num() == 0)
	{
		return;
	}
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (!CylinderMesh || !ConeMesh || !BaseMaterial)
	{
		return;
	}
	auto Setup = [&](UInstancedStaticMeshComponent* Comp, UStaticMesh* Shape, const FLinearColor& Color)
	{
		Comp->SetStaticMesh(Shape);
		UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(BaseMaterial, MeshActor);
		Mat->SetVectorParameterValue(TEXT("Color"), Color);
		Comp->SetMaterial(0, Mat);
		Comp->SetCastShadow(true);
		Comp->ClearInstances();
	};
	Setup(MeshActor->Trunks, CylinderMesh, FLinearColor(0.45f, 0.25f, 0.1f));
	Setup(MeshActor->Crowns, ConeMesh, FLinearColor(0.12f, 0.5f, 0.14f));

	// Les formes du moteur font 100 cm de haut et de large, centrées. Tronc : le tiers bas de l'arbre ; cime : un cône par-dessus.
	TArray<FTransform> TrunkTransforms;
	TArray<FTransform> CrownTransforms;
	TrunkTransforms.Reserve(Trees.Num());
	CrownTransforms.Reserve(Trees.Num());
	const float Tall = Settings->TreeHeight;
	for (const FABTree& Tree : Trees)
	{
		const float Ground = ReferenceZ + GetHeight(Tree.Pos);
		const float H = Tall * Tree.Scale;
		const float TrunkH = H * 0.35f;
		const float CrownH = H * 0.85f;
		const float Trunk = Settings->TrunkRadius * 2.f * Tree.Scale / 100.f;
		const float Crown = H * 0.45f / 100.f;
		const float Yaw = 360.f * FMath::Frac(Tree.Pos.X * 0.0137f + Tree.Pos.Y * 0.0071f);
		TrunkTransforms.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Tree.Pos, Ground + TrunkH * 0.5f), FVector(Trunk, Trunk, TrunkH / 100.f)));
		CrownTransforms.Add(FTransform(FRotator(0.f, Yaw, 0.f), FVector(Tree.Pos, Ground + H * 0.15f + CrownH * 0.5f), FVector(Crown, Crown, CrownH / 100.f)));
	}
	MeshActor->Trunks->AddInstances(TrunkTransforms, false, /*bWorldSpace*/ true);
	MeshActor->Crowns->AddInstances(CrownTransforms, false, /*bWorldSpace*/ true);
}

// ---------- Vue et flèches ----------

bool UABTerrainSubsystem::HasLineOfSight(const FVector2D& From, const FVector2D& To) const
{
	if (Width <= 0 || !Settings || !Settings->bTerrainBlocksSight)
	{
		return true;
	}
	const float Dist = FVector2D::Distance(From, To);
	if (Dist < CellSize)
	{
		return true;
	}
	const float Eye = Settings->SightEyeHeight;
	const float Z0 = GetHeight(From) + Eye;
	const float Z1 = GetHeight(To) + Eye;
	const float Canopy = Settings->TreeHeight;
	const int32 Steps = FMath::Max(2, FMath::CeilToInt(Dist / CellSize));
	float Remaining = 1.f;	// part de la vue encore claire
	for (int32 i = 1; i < Steps; ++i)
	{
		const float T = static_cast<float>(i) / Steps;
		const FVector2D P = FMath::Lerp(From, To, T);
		const float Ground = GetHeight(P);
		const float LineZ = FMath::Lerp(Z0, Z1, T);
		if (Ground > LineZ)
		{
			return false;	// une bosse masque la cible
		}
		const FABTerrainCell* Cell = GetCell(P);
		if (Cell && LineZ - Ground < Canopy)
		{
			Remaining *= 1.f - (Settings->Soils.IsValidIndex(Cell->Soil) ? Settings->Soils[Cell->Soil].SightBlock : 0.f);
			if (Remaining <= 0.3f)
			{
				return false;
			}
		}
	}
	return true;
}

bool UABTerrainSubsystem::SegmentHitsTree(const FVector& A, const FVector& B, float& OutT) const
{
	if (Width <= 0 || Trees.Num() == 0 || !Settings || !Settings->bTreesStopArrows)
	{
		return false;
	}
	const FVector2D A2(A.X, A.Y);
	const FVector2D D2(B.X - A.X, B.Y - A.Y);
	const float Len2 = D2.SizeSquared();
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(Len2) / CellSize));
	bool bHit = false;
	OutT = 2.f;
	for (int32 s = 0; s <= Steps; ++s)
	{
		const FVector2D P = A2 + D2 * (static_cast<float>(s) / Steps);
		const int32 I0 = FMath::FloorToInt((P.X - Origin.X) / CellSize);
		const int32 J0 = FMath::FloorToInt((P.Y - Origin.Y) / CellSize);
		for (int32 J = FMath::Max(J0 - 1, 0); J <= FMath::Min(J0 + 1, Height - 1); ++J)
		{
			for (int32 I = FMath::Max(I0 - 1, 0); I <= FMath::Min(I0 + 1, Width - 1); ++I)
			{
				const int32 K = I + J * Width;
				for (int32 t = TreeStart[K]; t < TreeStart[K + 1]; ++t)
				{
					const FABTree& Tree = Trees[t];
					const float R = Settings->TrunkRadius * Tree.Scale;
					// Point du segment le plus proche du tronc.
					const float Along = Len2 > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Tree.Pos - A2, D2) / Len2, 0.f, 1.f) : 0.f;
					if (FVector2D::DistSquared(A2 + D2 * Along, Tree.Pos) > R * R || Along >= OutT)
					{
						continue;
					}
					// Le tronc n'arrête la flèche que si elle passe sous la cime.
					const float Z = A.Z + (B.Z - A.Z) * Along;
					if (Z - GetHeight(Tree.Pos) <= Settings->TreeHeight * Tree.Scale)
					{
						OutT = Along;
						bHit = true;
					}
				}
			}
		}
	}
	return bHit;
}

float UABTerrainSubsystem::ArrowStopChance(const FVector& A, const FVector& B) const
{
	if (Width <= 0 || !Settings || !Settings->bTreesStopArrows)
	{
		return 0.f;
	}
	const FVector2D Mid((A.X + B.X) * 0.5f, (A.Y + B.Y) * 0.5f);
	const FABTerrainCell* Cell = GetCell(Mid);
	if (!Cell || !Settings->Soils.IsValidIndex(Cell->Soil) || (A.Z + B.Z) * 0.5f - GetHeight(Mid) > Settings->TreeHeight)
	{
		return 0.f;
	}
	return Settings->Soils[Cell->Soil].ArrowStop * FVector::Dist(A, B) / CellSize;
}

float UABTerrainSubsystem::CliffSpeedFactor(const FVector2D& P, const FVector2D& Dir, bool bMounted) const
{
	if (Width <= 0 || !Settings)
	{
		return 1.f;
	}
	// Graduel : rien sous SteepSlope (la perte de vitesse de la pente forte s'applique déjà), puis de plus en plus
	// jusqu'à CliffSlope, où l'on garde CliffSpeedFoot / CliffSpeedMounted de la vitesse.
	const float Slope = FMath::Abs(GetSlope(P, Dir, CellSize));
	const float T = FMath::Clamp((Slope - Settings->SteepSlope) / FMath::Max(Settings->CliffSlope - Settings->SteepSlope, 0.01f), 0.f, 1.f);
	return FMath::Lerp(1.f, bMounted ? Settings->CliffSpeedMounted : Settings->CliffSpeedFoot, T);
}

float UABTerrainSubsystem::PathTime(const FVector2D& A, const FVector2D& B, bool bMounted) const
{
	const float Dist = FVector2D::Distance(A, B);
	if (Width <= 0 || !Settings || Dist < 1.f)
	{
		return Dist;
	}
	const FVector2D Dir = (B - A) / Dist;
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dist / CellSize));
	const float Seg = Dist / Steps;
	float Time = 0.f;
	for (int32 i = 0; i < Steps; ++i)
	{
		const FVector2D P = A + Dir * (Seg * (i + 0.5f));
		const float Steep = FMath::Clamp(GetSlope(P, Dir, CellSize) / FMath::Max(Settings->SteepSlope, 0.01f), -1.f, 1.f);
		float Speed = GetSoilType(P).Speed * (1.f - (Steep > 0.f ? Settings->UphillSpeedLoss * Steep : Settings->DownhillSpeedLoss * -Steep)) * CliffSpeedFactor(P, Dir, bMounted);
		if (bMounted && IsForest(P))
		{
			Speed *= Settings->MountedForestSpeed;
		}
		Time += Seg / FMath::Max(Speed, 0.1f);
	}
	return Time;
}

bool UABTerrainSubsystem::RoadWaypoint(const FVector2D& From, const FVector2D& To, bool bMounted, FVector2D& OutWaypoint) const
{
	if (Width <= 0 || !Settings || RoadPaths.Num() == 0)
	{
		return false;
	}
	const float Direct = PathTime(From, To, bMounted);
	float BestTime = Direct * (1.f - Settings->RoadMinGain);
	bool bFound = false;
	for (const TArray<FVector2D>& Path : RoadPaths)
	{
		if (Path.Num() < 2) { continue; }
		int32 IA = 0, IB = 0;
		float DA = MAX_flt, DB = MAX_flt;
		for (int32 q = 0; q < Path.Num(); ++q)
		{
			const float da = FVector2D::DistSquared(Path[q], From);
			const float db = FVector2D::DistSquared(Path[q], To);
			if (da < DA) { DA = da; IA = q; }
			if (db < DB) { DB = db; IB = q; }
		}
		if (FMath::Sqrt(DA) > Settings->RoadSeekRadius) { continue; }
		float RoadTime = PathTime(From, Path[IA], bMounted) + PathTime(Path[IB], To, bMounted);
		const int32 Lo = FMath::Min(IA, IB), Hi = FMath::Max(IA, IB);
		for (int32 q = Lo; q < Hi; ++q)
		{
			RoadTime += FVector2D::Distance(Path[q], Path[q + 1]) / FMath::Max(Settings->SoilOf(EABSoil::Road).Speed, 0.1f);
		}
		if (RoadTime < BestTime)
		{
			BestTime = RoadTime;
			bFound = true;
			if (IA == IB)
			{
				OutWaypoint = To;
			}
			else
			{
				// On vise un point plus loin sur la route, dans le sens de l'arrivée.
				const int32 Dir = IB > IA ? 1 : -1;
				float Walked = 0.f;
				int32 Q = IA;
				while (Q != IB && Walked < Settings->RoadLookAhead)
				{
					Walked += FVector2D::Distance(Path[Q], Path[Q + Dir]);
					Q += Dir;
				}
				OutWaypoint = Path[Q];
			}
		}
	}
	return bFound;
}
