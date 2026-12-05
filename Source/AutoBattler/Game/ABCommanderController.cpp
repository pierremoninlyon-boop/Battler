#include "Game/ABCommanderController.h"
#include "Game/ABTuningMenu.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/Layout/SBox.h"
#include "Simulation/ABBattleSubsystem.h"
#include "Game/ABCameraPawn.h"
#include "Game/ABBattleSetup.h"
#include "Game/ABDeploymentZone.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "Simulation/ABBattleSubsystem.h"

AABCommanderController::AABCommanderController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
}

void AABCommanderController::CreateInputObjects()
{
	if (MappingContext)
	{
		return;
	}

	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = Type;
		return A;
	};

	PanForwardAction  = MakeAction(TEXT("IA_PanForward"), EInputActionValueType::Axis1D);
	PanRightAction    = MakeAction(TEXT("IA_PanRight"), EInputActionValueType::Axis1D);
	ZoomAction        = MakeAction(TEXT("IA_Zoom"), EInputActionValueType::Axis1D);
	RotateLeftAction  = MakeAction(TEXT("IA_RotateLeft"), EInputActionValueType::Boolean);
	RotateRightAction = MakeAction(TEXT("IA_RotateRight"), EInputActionValueType::Boolean);
	RestartSameAction = MakeAction(TEXT("IA_RestartSame"), EInputActionValueType::Boolean);
	RestartNewAction  = MakeAction(TEXT("IA_RestartNew"), EInputActionValueType::Boolean);
	StartBattleAction = MakeAction(TEXT("IA_StartBattle"), EInputActionValueType::Boolean);
	SpeedAction       = MakeAction(TEXT("IA_Speed"), EInputActionValueType::Boolean);
	VisionAction      = MakeAction(TEXT("IA_Vision"), EInputActionValueType::Boolean);
	HeatAction        = MakeAction(TEXT("IA_Heat"), EInputActionValueType::Boolean);
	FogAction         = MakeAction(TEXT("IA_Fog"), EInputActionValueType::Boolean);
	ViewClassAction   = MakeAction(TEXT("IA_ViewClass"), EInputActionValueType::Boolean);
	FormationsAction  = MakeAction(TEXT("IA_Formations"), EInputActionValueType::Boolean);
	TuningMenuAction  = MakeAction(TEXT("IA_TuningMenu"), EInputActionValueType::Boolean);
	StressAction      = MakeAction(TEXT("IA_Stress"), EInputActionValueType::Boolean);
	DragAction        = MakeAction(TEXT("IA_Drag"), EInputActionValueType::Boolean);
	RotateDragAction  = MakeAction(TEXT("IA_RotateDrag"), EInputActionValueType::Boolean);
	MouseMoveAction   = MakeAction(TEXT("IA_MouseMove"), EInputActionValueType::Axis2D);

	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Commander"));

	auto MapNegated = [this](UInputAction* Action, FKey Key)
	{
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(Action, Key);
		Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
	};

	// Clavier AZERTY : Z/S avant-arrière, Q/D gauche-droite. Les flèches marchent aussi.
	MappingContext->MapKey(PanForwardAction, EKeys::Z);
	MappingContext->MapKey(PanForwardAction, EKeys::Up);
	MapNegated(PanForwardAction, EKeys::S);
	MapNegated(PanForwardAction, EKeys::Down);
	MappingContext->MapKey(PanRightAction, EKeys::D);
	MappingContext->MapKey(PanRightAction, EKeys::Right);
	MapNegated(PanRightAction, EKeys::Q);
	MapNegated(PanRightAction, EKeys::Left);

	MappingContext->MapKey(ZoomAction, EKeys::MouseWheelAxis);
	MappingContext->MapKey(RotateLeftAction, EKeys::A);
	MappingContext->MapKey(RotateRightAction, EKeys::E);

	// Clic molette maintenu + souris : glisser la caméra.
	MappingContext->MapKey(DragAction, EKeys::MiddleMouseButton);
	MappingContext->MapKey(MouseMoveAction, EKeys::Mouse2D);
	// Clic droit maintenu + souris : faire tourner la caméra autour du point visé (touche facile à changer ici).
	MappingContext->MapKey(RotateDragAction, EKeys::RightMouseButton);

	// Débogage : Espace lance la bataille, R la relance à l'identique, N avec une nouvelle graine.
	MappingContext->MapKey(StartBattleAction, EKeys::SpaceBar);
	MappingContext->MapKey(RestartSameAction, EKeys::R);
	MappingContext->MapKey(RestartNewAction, EKeys::N);
	// T : vitesse de la bataille ×1, ×2, ×4.
	MappingContext->MapKey(SpeedAction, EKeys::T);
	// V : cônes de vision (aucun, officiers, tous les soldats).
	MappingContext->MapKey(VisionAction, EKeys::V);
	MappingContext->MapKey(HeatAction, EKeys::H);
	MappingContext->MapKey(FogAction, EKeys::F);
	MappingContext->MapKey(ViewClassAction, EKeys::J);
	MappingContext->MapKey(FormationsAction, EKeys::G);
	MappingContext->MapKey(TuningMenuAction, EKeys::M);
	// B : test de charge (armées copiées 1, 2, 5, 10, 20, 40 fois).
	MappingContext->MapKey(StressAction, EKeys::B);
}

void AABCommanderController::SetupInputComponent()
{
	Super::SetupInputComponent();
	CreateInputObjects();

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input)
	{
		UE_LOG(LogTemp, Error, TEXT("Enhanced Input n'est pas actif : vérifie Config/DefaultEngine.ini"));
		return;
	}

	Input->BindAction(PanForwardAction, ETriggerEvent::Triggered, this, &AABCommanderController::OnPanForward);
	Input->BindAction(PanRightAction, ETriggerEvent::Triggered, this, &AABCommanderController::OnPanRight);
	Input->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &AABCommanderController::OnZoom);
	Input->BindAction(RotateLeftAction, ETriggerEvent::Started, this, &AABCommanderController::OnRotateLeft);
	Input->BindAction(RotateRightAction, ETriggerEvent::Started, this, &AABCommanderController::OnRotateRight);
	Input->BindAction(StartBattleAction, ETriggerEvent::Started, this, &AABCommanderController::OnStartBattle);
	Input->BindAction(RestartSameAction, ETriggerEvent::Started, this, &AABCommanderController::OnRestartSame);
	Input->BindAction(RestartNewAction, ETriggerEvent::Started, this, &AABCommanderController::OnRestartNew);
	Input->BindAction(SpeedAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleSpeed);
	Input->BindAction(VisionAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleVision);
	Input->BindAction(HeatAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleHeat);
	Input->BindAction(FogAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleFog);
	Input->BindAction(ViewClassAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleViewClass);
	Input->BindAction(FormationsAction, ETriggerEvent::Started, this, &AABCommanderController::OnToggleFormations);
	Input->BindAction(TuningMenuAction, ETriggerEvent::Started, this, &AABCommanderController::OnToggleTuningMenu);
	Input->BindAction(StressAction, ETriggerEvent::Started, this, &AABCommanderController::OnCycleStress);
	Input->BindAction(DragAction, ETriggerEvent::Started, this, &AABCommanderController::OnDragStart);
	Input->BindAction(DragAction, ETriggerEvent::Completed, this, &AABCommanderController::OnDragStop);
	Input->BindAction(RotateDragAction, ETriggerEvent::Started, this, &AABCommanderController::OnRotateDragStart);
	Input->BindAction(RotateDragAction, ETriggerEvent::Completed, this, &AABCommanderController::OnRotateDragStop);
	Input->BindAction(MouseMoveAction, ETriggerEvent::Triggered, this, &AABCommanderController::OnMouseMove);
}

void AABCommanderController::BeginPlay()
{
	Super::BeginPlay();

	if (UEnhancedInputLocalPlayerSubsystem* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Sub->AddMappingContext(MappingContext, 0);
	}

	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	SetInputMode(Mode);
}

void AABCommanderController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	// Test de l'étape 1 : une sphère suit le sol sous la souris, verte dans ta zone, rouge ailleurs.
	FHitResult Hit;
	if (GetHitResultUnderCursor(ECC_Visibility, false, Hit))
	{
		bool bInMyZone = false;
		for (TActorIterator<AABDeploymentZone> It(GetWorld()); It; ++It)
		{
			if (It->Team == 0 && It->ContainsPoint(FVector2D(Hit.ImpactPoint)))
			{
				bInMyZone = true;
			}
		}
		DrawDebugSphere(GetWorld(), Hit.ImpactPoint, 60.f, 12, bInMyZone ? FColor::Green : FColor::Red);
	}
}

void AABCommanderController::OnPanForward(const FInputActionValue& Value)
{
	if (AABCameraPawn* Cam = GetPawn<AABCameraPawn>())
	{
		Cam->AddPanInput(FVector2D(Value.Get<float>(), 0.f));
	}
}

void AABCommanderController::OnPanRight(const FInputActionValue& Value)
{
	if (AABCameraPawn* Cam = GetPawn<AABCameraPawn>())
	{
		Cam->AddPanInput(FVector2D(0.f, Value.Get<float>()));
	}
}

void AABCommanderController::OnZoom(const FInputActionValue& Value)
{
	if (AABCameraPawn* Cam = GetPawn<AABCameraPawn>())
	{
		Cam->AddZoomInput(Value.Get<float>());
	}
}

void AABCommanderController::OnRotateLeft()
{
	if (AABCameraPawn* Cam = GetPawn<AABCameraPawn>()) { Cam->RotateQuarter(-1); }
}

void AABCommanderController::OnRotateRight()
{
	if (AABCameraPawn* Cam = GetPawn<AABCameraPawn>()) { Cam->RotateQuarter(+1); }
}

void AABCommanderController::OnStartBattle()
{
	if (AABBattleSetup* Setup = AABBattleSetup::Find(this)) { Setup->StartBattle(); }
}

void AABCommanderController::OnCycleSpeed()
{
	static const float Speeds[] = { 1.f, 2.f, 4.f };
	SpeedIndex = (SpeedIndex + 1) % UE_ARRAY_COUNT(Speeds);
	const float Speed = Speeds[SpeedIndex];

	// Tout le monde accélère (simulation comprise)...
	UGameplayStatics::SetGlobalTimeDilation(this, Speed);
	// ... sauf la caméra, qui garde sa vitesse normale.
	if (APawn* Cam = GetPawn())
	{
		Cam->CustomTimeDilation = 1.f / Speed;
	}
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, FString::Printf(TEXT("Vitesse ×%.0f"), Speed));
	}
}

void AABCommanderController::OnCycleVision()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->DebugVisionLevel = (Battle->DebugVisionLevel + 1) % 3;
		static const TCHAR* Names[] = { TEXT("Cônes de vision : aucun"), TEXT("Cônes de vision : officiers"), TEXT("Cônes de vision : tous les soldats") };
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, Names[Battle->DebugVisionLevel]);
		}
	}
}

void AABCommanderController::OnCycleStress()
{
	if (AABBattleSetup* Setup = AABBattleSetup::Find(this)) { Setup->CycleStressCopies(); }
}

void AABCommanderController::OnRestartSame()
{
	if (AABBattleSetup* Setup = AABBattleSetup::Find(this)) { Setup->Redeploy(false); }
}

void AABCommanderController::OnRestartNew()
{
	if (AABBattleSetup* Setup = AABBattleSetup::Find(this)) { Setup->Redeploy(true); }
}

void AABCommanderController::OnDragStart()
{
	bDragging = true;
}

void AABCommanderController::OnDragStop()
{
	bDragging = false;
}

void AABCommanderController::OnRotateDragStart()
{
	bRotateDragging = true;
}

void AABCommanderController::OnRotateDragStop()
{
	bRotateDragging = false;
}

void AABCommanderController::OnMouseMove(const FInputActionValue& Value)
{
	AABCameraPawn* Cam = GetPawn<AABCameraPawn>();
	if (Cam && bRotateDragging)
	{
		Cam->AddRotateDragInput(Value.Get<FVector2D>().X);
		return;
	}
	if (!bDragging)
	{
		return;
	}
	if (Cam)
	{
		int32 SizeX = 0;
		int32 SizeY = 0;
		GetViewportSize(SizeX, SizeY);
		Cam->AddDragInput(Value.Get<FVector2D>(), static_cast<float>(SizeX));
	}
}

void AABCommanderController::OnCycleHeat()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->DebugHeatLevel = (Battle->DebugHeatLevel + 1) % 7;
		static const TCHAR* Names[] = { TEXT("Chaleur : aucune"), TEXT("Chaleur : camp 0 (rouge)"), TEXT("Chaleur : camp 1 (bleu)"), TEXT("Chaleur : les deux camps"), TEXT("Chaleur : blobs de l'officier (16 m)"), TEXT("Cohésion : enveloppes des troupes"), TEXT("Vue globale : danger + terrain + couches (J = type d'unité ; jaune→rouge sombre = danger, vert→bleu = attirant)") };
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, Names[Battle->DebugHeatLevel]);
		}
	}
}

void AABCommanderController::OnToggleTuningMenu()
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	if (TuningMenu.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(TuningMenu.ToSharedRef());
		TuningMenu.Reset();
		return;
	}
	TuningMenu = SNew(SBox)
		.Visibility(EVisibility::SelfHitTestInvisible)
		.HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(10.f)
		[
			SNew(SABTuningMenu).Battle(GetWorld()->GetSubsystem<UABBattleSubsystem>())
		];
	GEngine->GameViewport->AddViewportWidgetContent(TuningMenu.ToSharedRef(), 50);
}

void AABCommanderController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (TuningMenu.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(TuningMenu.ToSharedRef());
	}
	TuningMenu.Reset();
	Super::EndPlay(Reason);
}

void AABCommanderController::OnToggleFormations()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->DebugFormations = !Battle->DebugFormations;
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, Battle->DebugFormations ? TEXT("Formations : boîtes des troupes affichées") : TEXT("Formations : masquées"));
		}
	}
}

void AABCommanderController::OnCycleViewClass()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->DebugViewClass = (Battle->DebugViewClass + 1) % 6;
		Battle->DebugHeatLevel = 6;	// J ouvre aussi la vue globale
		static const TCHAR* Names[] = {
			TEXT("Vue globale : fantassin, camp 0 (rouge)"), TEXT("Vue globale : archer, camp 0 (rouge)"), TEXT("Vue globale : cavalier, camp 0 (rouge)"),
			TEXT("Vue globale : fantassin, camp 1 (bleu)"), TEXT("Vue globale : archer, camp 1 (bleu)"), TEXT("Vue globale : cavalier, camp 1 (bleu)") };
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, Names[Battle->DebugViewClass]);
		}
	}
}

void AABCommanderController::OnCycleFog()
{
	if (UABBattleSubsystem* Battle = GetWorld()->GetSubsystem<UABBattleSubsystem>())
	{
		Battle->DebugFogMode = (Battle->DebugFogMode + 1) % 4;
		static const TCHAR* Names[] = { TEXT("Brouillard : tout révélé"), TEXT("Brouillard : vision du camp 0 (rouge)"), TEXT("Brouillard : vision du camp 1 (bleu)"), TEXT("Brouillard : vision des deux camps") };
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::White, Names[Battle->DebugFogMode]);
		}
	}
}
