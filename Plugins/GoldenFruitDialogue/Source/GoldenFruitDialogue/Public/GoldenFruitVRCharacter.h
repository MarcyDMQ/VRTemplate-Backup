#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GoldenFruitVRCharacter.generated.h"

class UCameraComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UHapticFeedbackEffect_Curve;
class UInputAction;
class UInputMappingContext;
class UMotionControllerComponent;
class UPrimitiveComponent;
class USkeletalMeshComponent;
class USphereComponent;
enum class EControllerHand : uint8;
struct FInputActionValue;

DECLARE_DYNAMIC_DELEGATE(FGoldenFruitRefreshSceneSubtitle);
DECLARE_MULTICAST_DELEGATE_OneParam(FGoldenFruitDialogueLanguageChanged, bool);

UCLASS()
class GOLDENFRUITDIALOGUE_API UGoldenFruitGameInstance : public UGameInstance
{
    GENERATED_BODY()

public:
    virtual TSubclassOf<AGameModeBase> OverrideGameModeClass(TSubclassOf<AGameModeBase> GameModeClass,
        const FString& MapName, const FString& Options, const FString& Portal) const override;

    bool UsesEnglishDialogue() const { return bUseEnglishDialogue; }
    void ToggleDialogueLanguage();
    bool HasActiveSceneSubtitle() const { return ActiveSceneSubtitle.IsValid() && RefreshSceneSubtitle.IsBound(); }
    FGoldenFruitDialogueLanguageChanged OnDialogueLanguageChanged;

    UFUNCTION(BlueprintPure, Category = "Dialogue", meta = (WorldContext = "WorldContextObject"))
    static FText GetLocalizedSceneDialoguePage(const UObject* WorldContextObject, int32 PageIndex,
        const TArray<FText>& DialoguePages, const TArray<FText>& ChineseDialoguePages);

    UFUNCTION(BlueprintCallable, Category = "Dialogue", meta = (DefaultToSelf = "Trigger"))
    static void RegisterSceneSubtitle(AActor* Trigger, FGoldenFruitRefreshSceneSubtitle Refresh);

    UFUNCTION(BlueprintCallable, Category = "Dialogue", meta = (DefaultToSelf = "Trigger"))
    static void UnregisterSceneSubtitle(AActor* Trigger);

private:
    bool bUseEnglishDialogue = true;
    TWeakObjectPtr<AActor> ActiveSceneSubtitle;
    FGoldenFruitRefreshSceneSubtitle RefreshSceneSubtitle;
};

UCLASS()
class GOLDENFRUITDIALOGUE_API AGoldenFruitVRGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AGoldenFruitVRGameMode();
};

UCLASS()
class GOLDENFRUITDIALOGUE_API AGoldenFruitVRCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AGoldenFruitVRCharacter();
    virtual void Tick(float DeltaSeconds) override;
    virtual void PawnClientRestart() override;
    virtual void UnPossessed() override;
    void AlignHeadAfterTeleport();
    UMotionControllerComponent* GetRightGrip() const;
    USphereComponent* GetRightHandTouch() const;

    void PlayDialogueHaptic();
    void PlayContactHaptic(float DurationScale = 1.0f);
    void UpdateSpiritContactHaptic(bool bTouchingSpirit);

#if WITH_EDITOR
    void ConfigurePreviewHand(USkeletalMeshComponent& PreviewHand, bool bLeft, float PhysicalScale) const;
#endif

protected:
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void Move(const FInputActionValue& Value);
    void StartJump();
    void Turn(const FInputActionValue& Value);
    void ResetTurn();
    void RemoveVRInput();
    void FollowTrackedHead();
    bool PlayHapticPulse(EControllerHand Hand, float Strength, float Duration);

    UFUNCTION()
    void OnRightHandBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
        UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<USceneComponent> VROrigin;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<UCameraComponent> VRCamera;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<UMotionControllerComponent> LeftController;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<UMotionControllerComponent> RightController;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<USkeletalMeshComponent> LeftHandMesh;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<USkeletalMeshComponent> RightHandMesh;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<USphereComponent> LeftHandTouch;

    UPROPERTY(VisibleAnywhere, Category="VR")
    TObjectPtr<USphereComponent> RightHandTouch;

    UPROPERTY(EditAnywhere, Category = "VR|Haptics", meta = (ClampMin = "0.0", Units = "s",
        ToolTip = "Duration of the dialogue and contact pulses. The Pad language button uses half this duration. Zero disables these pulses."))
    float HapticPulseDuration = 0.11f;

    UPROPERTY(Transient)
    TObjectPtr<UHapticFeedbackEffect_Curve> LeftHapticPulse;

    UPROPERTY(Transient)
    TObjectPtr<UHapticFeedbackEffect_Curve> RightHapticPulse;

    UPROPERTY(Transient)
    TObjectPtr<UHapticFeedbackEffect_Curve> SpiritContactHaptic;

    double RightPulseEndTime = 0.0;
    bool bSpiritContactHapticPlaying = false;

    UPROPERTY()
    TObjectPtr<UInputMappingContext> VRMapping;

    UPROPERTY()
    TObjectPtr<UInputAction> MoveAction;

    UPROPERTY()
    TObjectPtr<UInputAction> JumpAction;

    UPROPERTY()
    TObjectPtr<UInputAction> TurnAction;

    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
    bool bTurnLatched = false;
};
