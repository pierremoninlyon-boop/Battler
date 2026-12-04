#include "Game/ABTuningMenu.h"
#include "Data/ABBehaviorTuning.h"
#include "Simulation/ABBattleSubsystem.h"
#include "HAL/PlatformApplicationMisc.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

UABBehaviorTuning* SABTuningMenu::Tuning() const
{
	return Battle.IsValid() ? Battle->GetEditableTuning() : nullptr;
}

void SABTuningMenu::Construct(const FArguments& InArgs)
{
	Battle = InArgs._Battle;

	// Tous les réglages (float, int, bool) dans l'ordre où ils sont écrits dans le code.
	const UABBehaviorTuning* Defaults = Battle.IsValid() ? Battle->GetSourceTuning() : GetDefault<UABBehaviorTuning>();
	TArray<FProperty*> Props;
	for (TFieldIterator<FProperty> It(UABBehaviorTuning::StaticClass(), EFieldIterationFlags::None); It; ++It)
	{
		if (CastField<FFloatProperty>(*It) || CastField<FIntProperty>(*It) || CastField<FBoolProperty>(*It))
		{
			Props.Add(*It);
		}
	}
	Props.Sort([](const FProperty& A, const FProperty& B) { return A.GetOffset_ForInternal() < B.GetOffset_ForInternal(); });
	TMap<FString, FString> LastComment;
	for (FProperty* P : Props)
	{
		FEntry E;
		E.Prop = P;
#if WITH_EDITORONLY_DATA
		E.Category = P->GetMetaData(TEXT("Category"));
		E.Own = P->GetMetaData(TEXT("ToolTip")).Replace(TEXT("\n"), TEXT(" "));
#endif
		if (E.Category.IsEmpty())
		{
			E.Category = TEXT("Divers");
		}
		if (!E.Own.IsEmpty())
		{
			LastComment.Add(E.Category, E.Own);
		}
		E.Group = LastComment.FindRef(E.Category);
		E.Name = P->GetName();
		if (const FFloatProperty* F = CastField<FFloatProperty>(P))
		{
			const float Def = F->GetPropertyValue_InContainer(Defaults);
			E.Min = Def >= 0.f ? 0.f : Def * 3.f;
			E.Max = Def > 0.f ? Def * 3.f : (Def < 0.f ? 0.f : 1.f);
		}
		else if (const FIntProperty* I = CastField<FIntProperty>(P))
		{
			const int32 Def = I->GetPropertyValue_InContainer(Defaults);
			E.Min = Def >= 0 ? 0.f : Def * 3.f;
			E.Max = FMath::Max(Def * 3.f, 10.f);
		}
#if WITH_EDITORONLY_DATA
		if (P->HasMetaData(TEXT("ClampMin"))) { E.Min = FCString::Atof(*P->GetMetaData(TEXT("ClampMin"))); }
		if (P->HasMetaData(TEXT("ClampMax"))) { E.Max = FCString::Atof(*P->GetMetaData(TEXT("ClampMax"))); }
#endif
		Entries.Add(E);
	}

	ChildSlot
	[
		SNew(SBox).WidthOverride(520.f)
		[
			SNew(SBorder).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.82f)).Padding(8.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Réglages (F1 pour fermer) — modifier en cours de bataille casse la reproductibilité")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11)).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						SNew(SSearchBox).HintText(FText::FromString(TEXT("Chercher un réglage…")))
							.OnTextChanged_Lambda([this](const FText& T) { Filter = T.ToString(); Rebuild(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f, 0.f, 0.f)
					[
						SNew(SButton).Text(FText::FromString(TEXT("Réinitialiser"))).OnClicked(this, &SABTuningMenu::OnReset)
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f, 0.f, 0.f)
					[
						SNew(SButton).Text(FText::FromString(TEXT("Copier les modifs"))).OnClicked(this, &SABTuningMenu::OnCopy)
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					[
						SAssignNew(List, SVerticalBox)
					]
				]
			]
		]
	];
	Rebuild();
}

void SABTuningMenu::Rebuild()
{
	List->ClearChildren();
	TArray<FString> Order;
	for (const FEntry& E : Entries)
	{
		Order.AddUnique(E.Category);
	}
	for (const FString& Category : Order)
	{
		TSharedRef<SVerticalBox> Body = SNew(SVerticalBox);
		int32 Shown = 0;
		for (const FEntry& E : Entries)
		{
			if (E.Category != Category || (!Filter.IsEmpty() && !E.Name.Contains(Filter) && !E.Own.Contains(Filter)))
			{
				continue;
			}
			Body->AddSlot().AutoHeight().Padding(0.f, 3.f)[MakeRow(E)];
			++Shown;
		}
		if (Shown == 0)
		{
			continue;
		}
		List->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SExpandableArea)
				.InitiallyCollapsed(Filter.IsEmpty())
				.AreaTitle(FText::FromString(FString::Printf(TEXT("%s (%d)"), *Category, Shown)))
				.BodyContent()[Body]
		];
	}
}

TSharedRef<SWidget> SABTuningMenu::MakeRow(const FEntry& E)
{
	FProperty* Prop = E.Prop;
	const FString Help = E.Own.IsEmpty() ? E.Group : E.Own;
	TSharedRef<SWidget> Control = SNullWidget::NullWidget;
	if (const FFloatProperty* F = CastField<FFloatProperty>(Prop))
	{
		Control = SNew(SSpinBox<float>)
			.MinSliderValue(E.Min).MaxSliderValue(E.Max).Delta((E.Max - E.Min) / 200.f).MinFractionalDigits(0).MaxFractionalDigits(3)
			.Value_Lambda([this, F]() { UABBehaviorTuning* T = Tuning(); return T ? F->GetPropertyValue_InContainer(T) : 0.f; })
			.OnValueChanged_Lambda([this, F](float V) { if (UABBehaviorTuning* T = Tuning()) { F->SetPropertyValue_InContainer(T, V); } });
	}
	else if (const FIntProperty* I = CastField<FIntProperty>(Prop))
	{
		Control = SNew(SSpinBox<int32>)
			.MinSliderValue(static_cast<int32>(E.Min)).MaxSliderValue(static_cast<int32>(E.Max))
			.Value_Lambda([this, I]() { UABBehaviorTuning* T = Tuning(); return T ? I->GetPropertyValue_InContainer(T) : 0; })
			.OnValueChanged_Lambda([this, I](int32 V) { if (UABBehaviorTuning* T = Tuning()) { I->SetPropertyValue_InContainer(T, V); } });
	}
	else if (const FBoolProperty* B = CastField<FBoolProperty>(Prop))
	{
		Control = SNew(SCheckBox)
			.IsChecked_Lambda([this, B]() { UABBehaviorTuning* T = Tuning(); return T && B->GetPropertyValue_InContainer(T) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, B](ECheckBoxState S) { if (UABBehaviorTuning* T = Tuning()) { B->SetPropertyValue_InContainer(T, S == ECheckBoxState::Checked); } });
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.5f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(E.Name)).ToolTipText(FText::FromString(Help)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
			]
			+ SHorizontalBox::Slot().FillWidth(0.5f)
			[
				Control
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(FText::FromString(E.Own)).AutoWrapText(true).Visibility(E.Own.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
				.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
		];
}

FReply SABTuningMenu::OnReset()
{
	if (Battle.IsValid())
	{
		Battle->ResetTuning();
	}
	return FReply::Handled();
}

FReply SABTuningMenu::OnCopy()
{
	// Les réglages qui diffèrent du Data Asset, une ligne chacun : à reporter dans l'asset pour les garder.
	FString Out;
	if (const UABBehaviorTuning* T = Tuning())
	{
		const UABBehaviorTuning* Base = Battle->GetSourceTuning();
		for (const FEntry& E : Entries)
		{
			FString A, B;
			E.Prop->ExportText_InContainer(0, A, T, T, nullptr, PPF_None);
			E.Prop->ExportText_InContainer(0, B, Base, Base, nullptr, PPF_None);
			if (A != B)
			{
				Out += FString::Printf(TEXT("%s = %s   (était %s)\n"), *E.Name, *A, *B);
			}
		}
	}
	FPlatformApplicationMisc::ClipboardCopy(*Out);
	return FReply::Handled();
}
