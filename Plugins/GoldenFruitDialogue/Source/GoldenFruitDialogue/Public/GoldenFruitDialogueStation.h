#pragma once

#include "GameFramework/Actor.h"
#include "GoldenFruitDialogueComponent.h"
#include "GoldenFruitDialogueStation.generated.h"

class APlayerController;
class ACharacter;
class UAudioComponent;
class UBoxComponent;
class UGoldenFruitTabletWidget;
class UGoldenFruitDialogueComponent;
class UGoldenFruitSpeechSubsystem;
class IInputProcessor;
class UInputAction;
class UInputMappingContext;
class UMotionControllerComponent;
class UPrimitiveComponent;
class USceneComponent;
class UProceduralMeshComponent;
class USoundWave;
class UWidgetComponent;
class FGoldenFruitTabletInputProcessor;
struct FInputActionValue;
struct FInputKeyEventArgs;

USTRUCT(BlueprintType)
struct GOLDENFRUITDIALOGUE_API FGoldenFruitPlatformDialogueLine
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Platform Dialogue", meta = (MultiLine = true))
    FString ChineseText;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Platform Dialogue", meta = (MultiLine = true))
    FString EnglishText;

    // Zero displays the text immediately without playing a voice clip.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Platform Dialogue", meta = (ClampMin = "0"))
    int32 VoiceClipCount = 3;

    // Time the finished line stays on the tablet before the next line starts.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Platform Dialogue", meta = (ClampMin = "0.0", Units = "s"))
    float DelayToNextLine = 2.0f;
};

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

    UFUNCTION(BlueprintCallable, Category = "Dialogue|Platform", meta = (UnsafeDuringActorConstruction = "true"))
    void QueuePlatformDialogue(const TArray<FGoldenFruitPlatformDialogueLine>& Lines);

    void BeginEnding();
    void HideTablet();
    void QueueScriptedDialogue(const TArray<FGoldenFruitPlatformDialogueLine>& Lines, FSimpleDelegate OnFinished);
    void EnableEndingRestart();
    FSimpleMulticastDelegate OnRightInteractPressed;
    FSimpleMulticastDelegate OnEndingRestartPressed;

    UFUNCTION(BlueprintCallable, Category = "Platform|Checkpoint", meta = (UnsafeDuringActorConstruction = "true"))
    void SetPlatformCheckpoint(AActor* Destination);

    bool IsPlatformDialoguePlaying() const
    {
        return ActivePlatformLine.IsSet() || NextPlatformLineTime.IsSet();
    }

    // Level mechanisms update the same stage used by both typed and spoken questions.
    UFUNCTION(BlueprintCallable, Category = "Dialogue")
    void SetDialogueStage(EGoldenFruitStage Stage);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue")
    EGoldenFruitStage CurrentStage = EGoldenFruitStage::GateClosed;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dialogue")
    EGoldenFruitAttitude DialogueAttitude = EGoldenFruitAttitude::Neutral;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Dialogue")
    bool bSpiritGuidanceAvailable = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue|Spirit Audio", meta = (ClampMin = "0.0", Units = "s"))
    float SpiritVoiceDelay = 2.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue|Spirit Audio", meta = (ClampMin = "0"))
    int32 SpiritVoiceClipCount = 3;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tablet")
    bool bStartWithTablet = true;

    UFUNCTION(BlueprintCallable, Category = "Tablet", meta = (UnsafeDuringActorConstruction = "true"))
    void GrantTablet();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tablet")
    TSoftClassPtr<UGoldenFruitTabletWidget> TabletWidgetClass;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|Desktop")
    FVector DesktopHoldOffset = FVector(55, -26, -5);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|Desktop")
    FVector DesktopTypingOffset = FVector(48, 0, 0);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|VR")
    FVector LeftHandTabletOffset = FVector(8, 0, 12);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|VR")
    FRotator LeftHandTabletRotation = FRotator(20, 180, 0);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tablet|VR", meta = (ClampMin = "0.1", UIMin = "0.5", UIMax = "1.5"))
    float VRTabletScale = 1.0f;

    UFUNCTION(CallInEditor, Category = "Tablet|VR", meta = (DisplayName = "Preview Held Tablet"))
    void PreviewHeldTablet();

    FTransform GetVRTabletTransform(float PhysicalScale) const;

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class FGoldenFruitTabletInputProcessor;

    TWeakObjectPtr<APlayerController> Player;
    FTimerHandle TabletGrantTimer;
    FTimerHandle PlayerInputTimer;
    FTimerHandle LeftTriggerTimer;
    FTimerHandle RightTriggerTimer;
    FTimerHandle RightInteractReleaseTimer;
    FTimerHandle ResetTimer;
    TWeakObjectPtr<AActor> PlatformCheckpoint;
    UPROPERTY(Transient)
    TObjectPtr<UGoldenFruitTabletWidget> Panel;
    TSharedPtr<IInputProcessor> TabletInputProcessor;
    TWeakObjectPtr<UMotionControllerComponent> LeftHand;

    UPROPERTY(Transient)
    TObjectPtr<UInputMappingContext> TabletInputContext;

    UPROPERTY(Transient)
    TObjectPtr<UInputAction> TabletInputAction;

    UPROPERTY(Transient)
    TObjectPtr<UInputAction> RightTriggerAction;

    UPROPERTY(Transient)
    TObjectPtr<UInputMappingContext> GamepadTriggerContext;

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> TabletMount;

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> TabletBody;

    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> TabletScreen;

    UPROPERTY(Transient)
    TObjectPtr<UBoxComponent> LanguageTouchBox;

    UPROPERTY(Transient)
    TObjectPtr<UAudioComponent> SpiritThinkingAudio;

    UPROPERTY(Transient)
    TArray<TObjectPtr<USoundWave>> LoadedSpiritThinkingClips;

    struct FSpiritVoicePhrase
    {
        double StartTime;
        int32 ClipCount;
    };

    TArray<FSpiritVoicePhrase> PendingSpiritVoicePhrases;
    FTimerHandle SpiritVoiceStartTimer;
    double SpiritVoiceEarliestStart = 0.0;
    int32 SpiritClipsRemaining = 0;
    int32 LastSpiritClipIndex = INDEX_NONE;

    struct FQueuedDialogueLine
    {
        FGoldenFruitPlatformDialogueLine Line;
        FSimpleDelegate OnFinished;
    };

    TArray<FQueuedDialogueLine> PendingPlatformLines;
    TOptional<FQueuedDialogueLine> ActivePlatformLine;
    TOptional<double> NextPlatformLineTime;
    double PlatformClipEndTime = 0.0;

    bool bDialogueOpen = false;
    bool bPreviousCursor = false;
    bool bUsingVR = false;
    bool bLeftTriggerHeld = false;
    bool bRightTriggerHeld = false;
    bool bResetChordConsumed = false;
    bool bRightInteractSent = false;
    bool bResetInProgress = false;
    bool bEndingInProgress = false;
    bool bEndingRestartEnabled = false;
    bool bEndingRestartArmed = false;

    void AttachPanel();
    void InitializePlayerInput();
    bool FilterGameplayTriggerKey(FInputKeyEventArgs& Event);
    void SetTriggerHeld(bool bLeft, bool bHeld);
    void UpdateEndingRestartChord();
    void PressLeftTrigger();
    void ReleaseLeftTrigger();
    void CancelLeftTrigger();
    void UpdateRightTrigger(const FInputActionValue& Value);
    void ReleaseRightTrigger();
    void SendRightInteract(bool bPressed);
    bool RequestPlayerReset();
    void ResetPlayer();
    bool FindCheckpointLocation(const ACharacter& Character, FVector& Location) const;
    void StartVoiceInput();
    bool TryToggleSceneSubtitleLanguage();
    void StopVoiceInput();
    void CancelVoiceInput();
    void FocusQuestion();
    void UpdateTabletPose(float DeltaSeconds = 0.0f);
    void UpdateLanguageTouchBox();
    void InitializeSpiritThinkingAudio();
    void StartNextSpiritPhrase();
    void PlayNextSpiritClip();
    void StartNextPlatformLine();
    void FinishPlatformLine();

    UFUNCTION()
    void ContinueSpiritPhrase();

    UFUNCTION()
    void ShowReply(const FString& Reply, const FString& Intent);

    UFUNCTION()
    void ShowError(const FText& Message);

    UFUNCTION()
    void UpdateBusy(bool bBusy);

    UFUNCTION()
    void ReceiveTranscript(const FString& Text, bool bEnglish);

    UFUNCTION()
    void OnLanguageButtonTouch(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
        UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
};
