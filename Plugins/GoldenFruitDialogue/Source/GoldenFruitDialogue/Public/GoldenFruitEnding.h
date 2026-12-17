#pragma once

#include "Components/StereoLayerComponent.h"
#include "GameFramework/SaveGame.h"
#include "GoldenFruitDialogueStation.h"
#include "GoldenFruitEnding.generated.h"

class ACharacter;
class APlayerController;
class AStaticMeshActor;
class SWidget;
class ULocalPlayer;
class UStaticMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;

UENUM()
enum class EGoldenFruitEndingState : uint8
{
    Available,
    PickupDialogue,
    Choosing,
    KeepDialogue,
    GiveDialogue,
    WaitingToFade,
    Fading,
    WhiteScreen,
    Restarting
};

UCLASS()
class UGoldenFruitCompletedRun : public USaveGame
{
    GENERATED_BODY()

public:
    UPROPERTY(SaveGame)
    double TotalSeconds = 0.0;

    UPROPERTY(SaveGame)
    double SpiritVisibleSeconds = 0.0;

    UPROPERTY(SaveGame)
    bool bGaveFruit = false;

    bool HasValidTiming() const;
    double GetSpiritVisibleRatio() const;
    EGoldenFruitAttitude GetNextAttitude(double Threshold) const;
};

UCLASS(Transient)
class UGoldenFruitEndingStereoLayer : public UStereoLayerComponent
{
    GENERATED_BODY()

public:
    UGoldenFruitEndingStereoLayer();
};

UCLASS()
class GOLDENFRUITDIALOGUE_API AGoldenFruitEnding : public AActor
{
    GENERATED_BODY()

public:
    AGoldenFruitEnding();

    UFUNCTION(CallInEditor, Category = "Ending|Fruit Display")
    void PreviewHeldFruit();

    const UStaticMeshComponent* GetWorldFruitMesh() const;
    FTransform GetVRHeldFruitTransform(float PhysicalScale) const;

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UPROPERTY(EditInstanceOnly, Category = "Ending|Scene")
    TObjectPtr<AStaticMeshActor> WorldFruit;

    UPROPERTY(EditInstanceOnly, Category = "Ending|Scene")
    TObjectPtr<ACharacter> Spirit;

    UPROPERTY(EditInstanceOnly, Category = "Ending|Scene")
    TObjectPtr<AGoldenFruitDialogueStation> DialogueStation;

    UPROPERTY(EditAnywhere, Category = "Ending|Pickup", meta = (ClampMin = "1.0", Units = "cm"))
    float DesktopPickupRange = 165.0f;

    UPROPERTY(EditAnywhere, Category = "Ending|Pickup", meta = (ClampMin = "0.0", Units = "cm"))
    float VRPickupPadding = 4.0f;

    UPROPERTY(EditAnywhere, Category = "Ending|Fruit Display")
    FTransform DesktopFruitTransform = FTransform(FRotator::ZeroRotator, FVector(68, 29, -14), FVector(0.14));

    UPROPERTY(EditAnywhere, Category = "Ending|Fruit Display", meta = (DisplayName = "VR Held Fruit Transform",
        ToolTip = "Position, rotation and scale of the held fruit relative to the right controller grip."))
    FTransform RightHandFruitTransform = FTransform(FRotator::ZeroRotator, FVector(9, 0, 5), FVector(0.11));

    UPROPERTY(EditAnywhere, Category = "Ending|Fruit Display",
        meta = (ToolTip = "View-space offset from the top of the held fruit. Z adds clearance above the fruit."))
    FVector ChoiceHintOffset = FVector(-4, 0, 4);

    UPROPERTY(EditAnywhere, Category = "Ending|Fruit Display", meta = (ClampMin = "0.1", Units = "cm"))
    float ChoiceHintSize = 2.6f;

    UPROPERTY(EditAnywhere, Category = "Ending|Dialogue")
    TArray<FGoldenFruitPlatformDialogueLine> PickupDialogue;

    UPROPERTY(EditAnywhere, Category = "Ending|Dialogue")
    TArray<FGoldenFruitPlatformDialogueLine> KeepDialogue;

    UPROPERTY(EditAnywhere, Category = "Ending|Dialogue")
    TArray<FGoldenFruitPlatformDialogueLine> GiveDialogue;

    UPROPERTY(EditAnywhere, Category = "Ending|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float ChoicePromptDelay = 1.5f;

    UPROPERTY(EditAnywhere, Category = "Ending|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float EndingFadeDelay = 3.0f;

    UPROPERTY(EditAnywhere, Category = "Ending|Timing", meta = (ClampMin = "0.01", Units = "s"))
    float WhiteFadeDuration = 2.0f;

    UPROPERTY(EditAnywhere, Category = "Ending|Timing", meta = (ClampMin = "0.01", Units = "s"))
    float SubtitleFadeDuration = 1.0f;

    UPROPERTY(EditAnywhere, Category = "Ending|Memory", meta = (ClampMin = "0.0", ClampMax = "1.0",
        ToolTip = "The previous player's spirit visibility ratio must exceed this threshold. 0.20 means 20 percent."))
    double SpiritVisibilityThreshold = 0.20;

    UPROPERTY(VisibleAnywhere, Category = "Ending|Components")
    TObjectPtr<UStaticMeshComponent> HeldFruit;

    UPROPERTY(VisibleAnywhere, Category = "Ending|Components")
    TObjectPtr<UTextRenderComponent> PickupHint;

    UPROPERTY(VisibleAnywhere, Category = "Ending|Components")
    TObjectPtr<UTextRenderComponent> ChoiceHint;

    UPROPERTY(VisibleInstanceOnly, Transient, Category = "Ending|State")
    EGoldenFruitEndingState State = EGoldenFruitEndingState::Available;

    FTimerHandle StoryTimer;
    bool bHasFruit = false;
    bool bGaveFruit = false;
    double RunSeconds = 0.0;
    double SpiritVisibleSeconds = 0.0;
    float SubtitleFadeSeconds = 0.0f;
    TSharedPtr<SWidget> EndingSubtitle;
    TWeakObjectPtr<ULocalPlayer> SubtitleViewportPlayer;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> SubtitleSurface;

    UPROPERTY(Transient)
    TObjectPtr<UGoldenFruitEndingStereoLayer> SubtitleLayer;

    void PickUpFruit();
    void UpdateHeldFruit(const APlayerController& Player);
    bool IsFruitTouchingSpirit() const;
    void OnPickupDialogueFinished();
    void ShowChoices();
    void OnRightInteractPressed();
    void ChooseEnding(bool bGive);
    void OnEndingDialogueFinished();
    void StartWhiteFade();
    void RecordSpiritVisibility(const APlayerController& Player, float DeltaSeconds);
    void ApplyPreviousRunAttitude();
    void FinishWhiteFade(APlayerController& Player);
    void ShowEndingSubtitle(APlayerController& Player);
    void UpdateEndingSubtitle(float DeltaSeconds);
    void RestartFromBeginning();
};
