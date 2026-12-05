#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ABCommanderController.generated.h"

class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

// Le joueur : caméra et touches de débogage.
// Les actions d'entrée sont créées en code, pour ne pas avoir à créer d'assets dans l'éditeur.
UCLASS()
class AUTOBATTLER_API AABCommanderController : public APlayerController
{
	GENERATED_BODY()

public:
	AABCommanderController();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void CreateInputObjects();

	void OnPanForward(const FInputActionValue& Value);
	void OnPanRight(const FInputActionValue& Value);
	void OnZoom(const FInputActionValue& Value);
	void OnRotateLeft();
	void OnRotateRight();
	void OnRestartSame();
	void OnRestartNew();
	void OnStartBattle();
	void OnCycleSpeed();
	void OnCycleVision();
	void OnCycleHeat();
	void OnCycleFog();
	void OnCycleViewClass();
	void OnToggleFormations();
	void OnToggleTuningMenu();
	void OnCycleStress();
	void OnDragStart();
	void OnDragStop();
	void OnMouseMove(const FInputActionValue& Value);
	void OnRotateDragStart();
	void OnRotateDragStop();

	TSharedPtr<class SWidget> TuningMenu;	// le menu des réglages (M), nul quand il est fermé
	bool bDragging = false;
	bool bRotateDragging = false;
	int32 SpeedIndex = 0;	// ×1, ×2, ×4

	UPROPERTY() TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY() TObjectPtr<UInputAction> PanForwardAction;
	UPROPERTY() TObjectPtr<UInputAction> PanRightAction;
	UPROPERTY() TObjectPtr<UInputAction> ZoomAction;
	UPROPERTY() TObjectPtr<UInputAction> RotateLeftAction;
	UPROPERTY() TObjectPtr<UInputAction> RotateRightAction;
	UPROPERTY() TObjectPtr<UInputAction> RestartSameAction;
	UPROPERTY() TObjectPtr<UInputAction> RestartNewAction;
	UPROPERTY() TObjectPtr<UInputAction> StartBattleAction;
	UPROPERTY() TObjectPtr<UInputAction> SpeedAction;
	UPROPERTY() TObjectPtr<UInputAction> VisionAction;
	UPROPERTY() TObjectPtr<UInputAction> HeatAction;
	UPROPERTY() TObjectPtr<UInputAction> FogAction;
	UPROPERTY() TObjectPtr<UInputAction> ViewClassAction;
	UPROPERTY() TObjectPtr<UInputAction> FormationsAction;
	UPROPERTY() TObjectPtr<UInputAction> TuningMenuAction;
	UPROPERTY() TObjectPtr<UInputAction> StressAction;
	UPROPERTY() TObjectPtr<UInputAction> DragAction;
	UPROPERTY() TObjectPtr<UInputAction> RotateDragAction;
	UPROPERTY() TObjectPtr<UInputAction> MouseMoveAction;
};
