#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UABBattleSubsystem;
class SVerticalBox;
class FProperty;

// Le menu des réglages en jeu (touche F1) : un curseur par réglage du tuning, rangés par catégorie dépliable,
// avec l'explication écrite dans le code. Il modifie la copie de travail de la simulation (pas le Data Asset).
class SABTuningMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SABTuningMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UABBattleSubsystem>, Battle)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	struct FEntry
	{
		FProperty* Prop = nullptr;
		FString Category;
		FString Name;
		FString Own;		// son propre commentaire
		FString Group;		// le dernier commentaire de sa catégorie avant lui (explique souvent tout un groupe)
		float Min = 0.f;
		float Max = 1.f;
	};

	void Rebuild();
	TSharedRef<SWidget> MakeRow(const FEntry& Entry);
	FReply OnReset();
	FReply OnCopy();
	class UABBehaviorTuning* Tuning() const;

	TWeakObjectPtr<UABBattleSubsystem> Battle;
	TArray<FEntry> Entries;
	TSharedPtr<SVerticalBox> List;
	FString Filter;
};
