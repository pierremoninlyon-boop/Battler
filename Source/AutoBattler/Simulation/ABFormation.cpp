#include "Simulation/ABFormation.h"

int32 ABFormation::FilesFor(EABFormation Formation, int32 Count, int32 BaseFiles)
{
	Count = FMath::Max(Count, 1);
	switch (Formation)
	{
	case EABFormation::Column:
		return FMath::Clamp(BaseFiles / 3, 2, Count);			// étroite et profonde
	case EABFormation::Hedgehog:
		return FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count)))); // bloc carré
	case EABFormation::Line:
	default:
		return FMath::Clamp(BaseFiles, 1, Count);
	}
}

void ABFormation::ComputeSlots(EABFormation Formation, int32 Count, int32 BaseFiles, float Spacing, TArray<FVector2D>& OutSlots)
{
	OutSlots.Reset(Count);
	if (Count <= 0)
	{
		return;
	}

	if (Formation == EABFormation::Wedge)
	{
		// Coin : la pointe devant, une rangée de plus à chaque rang (1, 2, 3...). Le dernier rang peut être incomplet.
		const int32 Rows = FMath::CeilToInt((FMath::Sqrt(8.f * Count + 1.f) - 1.f) * 0.5f);
		const float FrontX = (Rows - 1) * Spacing * 0.5f;
		int32 Row = 0;
		int32 RowStart = 0;
		for (int32 i = 0; i < Count; ++i)
		{
			if (i >= RowStart + Row + 1)
			{
				RowStart += Row + 1;
				++Row;
			}
			const int32 InRow = FMath::Min(Row + 1, Count - RowStart);
			OutSlots.Add(FVector2D(FrontX - Row * Spacing, ((i - RowStart) - (InRow - 1) * 0.5f) * Spacing));
		}
		return;
	}

	// Le hérisson est plus serré.
	const float S = (Formation == EABFormation::Hedgehog) ? Spacing * 0.8f : Spacing;
	const int32 Files = FilesFor(Formation, Count, BaseFiles);
	const int32 Ranks = FMath::DivideAndRoundUp(Count, Files);
	const float FrontX = (Ranks - 1) * S * 0.5f; // le premier rang est devant le centre

	for (int32 i = 0; i < Count; ++i)
	{
		const int32 Rank = i / Files;
		const int32 File = i % Files;
		// Le dernier rang peut être incomplet : on le centre.
		const int32 InThisRank = (Rank == Ranks - 1) ? (Count - Rank * Files) : Files;
		const float X = FrontX - Rank * S;
		const float Y = (File - (InThisRank - 1) * 0.5f) * S;
		OutSlots.Add(FVector2D(X, Y));
	}
}

FVector2D ABFormation::HalfExtent(EABFormation Formation, int32 Count, int32 BaseFiles, float Spacing)
{
	const float S = (Formation == EABFormation::Hedgehog) ? Spacing * 0.8f : Spacing;
	const int32 Files = FilesFor(Formation, Count, BaseFiles);
	const int32 Ranks = FMath::DivideAndRoundUp(FMath::Max(Count, 1), Files);
	return FVector2D(Ranks * S * 0.5f, Files * S * 0.5f);
}
