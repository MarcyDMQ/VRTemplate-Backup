#pragma once

#include "GameFramework/Actor.h"
#include "GoldenFruitDialogueStation.generated.h"

class APlayerController;
class SGoldenFruitDialoguePanel;
class UGoldenFruitDialogueComponent;
class UGoldenFruitSpeechSubsystem;
class IInputProcessor;
class UInputAction;
class UInputMappingContext;
class UMotionControllerComponent;
class USceneComponent;
class UStaticMeshComponent;
class UWidgetComponent;
class FGoldenFruitTabletInputProcessor;

UCLASS()
class GOLDENFRUITDIALOGUE_API AGoldenFruitDialogueStation : public AActor
{
    GENERATED_BODY()

public:
    AGoldenFruitDialogueStation();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue")
    TObjectPtr<UGoldenFruitDialogueComponent> Dialogue;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Speech")
    TObjectPtr<UGoldenFruitSpeechSubsystem> Speech;

    UFUNCTION(BlueprintCallable, Category = "Dialogue")
    void SetDialogueOpen(bool bOpen);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|Desktop")
    FVector DesktopHoldOffset = FVector(55, -30, -15);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|Desktop")
    FVector DesktopTypingOffset = FVector(48, 0, -4);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|VR")
    FVector LeftHandTabletOffset = FVector(8, 0, 12);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|VR")
    FRotator LeftHandTabletRotation = FRotator(20, 180, 0);

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class FGoldenFruitTabletInputProcessor;

    TWeakObjectPtr<APlayerController> Player;
    TSharedPtr<SGoldenFruitDialoguePanel> Panel;
    TSharedPtr<IInputProcessor> TabletInputProcessor;
    TWeakObjectPtr<UMotionControllerComponent> LeftHand;

    UPROPERTY(Transient)
    TObjectPtr<UInputMappingContext> TabletInputContext;

    UPROPERTY(Transient)
    TObjectPtr<UInputAction> TabletInputAction;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> TabletMount;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> TabletBody;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> TabletScreen;

    bool bDialogueOpen = false;
    bool bPreviousCursor = false;
    bool bUsingVR = false;

    void AttachPanel();
    void TogglePanel();
    void StartVoiceInput();
    void StopVoiceInput();
    void CancelVoiceInput();
    void FocusQuestion();
    void UpdateTabletPose(float DeltaSeconds = 0.0f);

    UFUNCTION()
    void ShowReply(const FString& Reply, const FString& Intent);

    UFUNCTION()
    void ShowError(const FText& Message);

    UFUNCTION()
    void UpdateBusy(bool bBusy);

    UFUNCTION()
    void ReceiveTranscript(const FString& Text, bool bEnglish);
};
