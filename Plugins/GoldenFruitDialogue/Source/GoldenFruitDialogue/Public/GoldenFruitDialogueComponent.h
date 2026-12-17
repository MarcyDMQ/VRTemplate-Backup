#pragma once

#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "Interfaces/IHttpRequest.h"
#include "GoldenFruitDialogueComponent.generated.h"

class UGoldenFruitLocalModelSubsystem;

UENUM(BlueprintType)
enum class EGoldenFruitStage : uint8
{
    GateClosed,
    GateOpen,
    AtTree UMETA(DisplayName = "At Tree (Barrier Cleared)"),
    TreeBarrier,
    AtStatue,
    BarrierCleared
};

UENUM(BlueprintType)
enum class EGoldenFruitAttitude : uint8
{
    Neutral,
    Friendly,
    Cold,
    Enthusiastic,
    WarmButCautious,
    Guarded,
    Tentative
};

UENUM(BlueprintType)
enum class EGoldenFruitLanguage : uint8
{
    Chinese,
    English
};

USTRUCT(BlueprintType)
struct GOLDENFRUITDIALOGUE_API FGoldenFruitSceneDialogueBackground
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Character", meta = (MultiLine = true))
    FString Background;

    UPROPERTY(EditAnywhere, Category = "Character", meta = (MultiLine = true))
    FString EnglishBackground;
};

USTRUCT()
struct FGoldenFruitAttitudeInstructions
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Attitude", meta = (MultiLine = true))
    FString Chinese;

    UPROPERTY(EditAnywhere, Category = "Attitude", meta = (MultiLine = true))
    FString English;
};

UCLASS(BlueprintType)
class GOLDENFRUITDIALOGUE_API UGoldenFruitSpiritProfile : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character", meta = (MultiLine = true))
    FString Background = TEXT("你是一只迷路的小精灵，正寻找回家的路。黄金柚子的气味能指引你回家。");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character", meta = (MultiLine = true))
    FString EnglishBackground = TEXT("You are a small, lost spirit looking for a way home. The scent of the golden pomelo can guide you home.");

    // Stage IDs select a single localized background for each request.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
    TMap<FName, FGoldenFruitSceneDialogueBackground> SceneDialogueBackgrounds;

    UPROPERTY(EditAnywhere, Category = "Character|Remembered Attitudes")
    FGoldenFruitAttitudeInstructions Enthusiastic = {
        TEXT("热情洋溢。像见到一起冒险的伙伴一样高兴，用鲜活的词和积极的鼓励给出提示。"),
        TEXT("Enthusiastic. Sound delighted to have a companion on the adventure. Use lively words and genuine encouragement.")};

    UPROPERTY(EditAnywhere, Category = "Character|Remembered Attitudes")
    FGoldenFruitAttitudeInstructions WarmButCautious = {
        TEXT("热情但谨慎。亲切地给一个具体提示，措辞留有余地，少用亲昵的称呼。"),
        TEXT("Warm but cautious. Offer one specific hint with warmth. Leave some room for uncertainty and avoid familiar nicknames.")};

    UPROPERTY(EditAnywhere, Category = "Character|Remembered Attitudes")
    FGoldenFruitAttitudeInstructions Guarded = {
        TEXT("冷淡防备。保持距离，句子短而直接，只给眼前必要的信息。"),
        TEXT("Cold and guarded. Keep your distance, speak briefly and directly, and give only the immediate information needed.")};

    UPROPERTY(EditAnywhere, Category = "Character|Remembered Attitudes")
    FGoldenFruitAttitudeInstructions Tentative = {
        TEXT("试探。带着好奇或轻微的犹豫开口，试着接近对方，同时把该给的提示说清楚。"),
        TEXT("Tentative. Sound curious or slightly hesitant, testing the waters while still making the hint clear.")};
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGoldenFruitReply, const FString&, Reply, const FString&, Intent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGoldenFruitError, const FText&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGoldenFruitBusyChanged, bool, bBusy);

UCLASS(ClassGroup = (GoldenFruit), meta = (BlueprintSpawnableComponent))
class GOLDENFRUITDIALOGUE_API UGoldenFruitDialogueComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr const TCHAR* WithholdIntent = TEXT("withhold");
    static bool IsStageHintIntent(EGoldenFruitStage Stage, const FString& Intent);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue")
    TObjectPtr<UGoldenFruitSpiritProfile> Profile;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Model")
    FString Endpoint = TEXT("http://127.0.0.1:8080/v1/chat/completions");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Model")
    FString Model = TEXT("golden-fruit");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Model", meta = (ClampMin = "0.1", Units = "s"))
    float TimeoutSeconds = 35.0f;

    UPROPERTY(BlueprintAssignable, Category = "Dialogue")
    FGoldenFruitReply OnReply;

    UPROPERTY(BlueprintAssignable, Category = "Dialogue")
    FGoldenFruitError OnError;

    UPROPERTY(BlueprintAssignable, Category = "Dialogue")
    FGoldenFruitBusyChanged OnBusyChanged;

    UFUNCTION(BlueprintCallable, Category = "Dialogue")
    bool SubmitQuestion(const FString& Question, EGoldenFruitStage Stage, EGoldenFruitAttitude Attitude,
        EGoldenFruitLanguage Language = EGoldenFruitLanguage::English);

    UFUNCTION(BlueprintCallable, Category = "Dialogue", meta = (UnsafeDuringActorConstruction = "true"))
    void RecordSceneDialogue(FName DialogueId);

    UFUNCTION(BlueprintPure, Category = "Dialogue")
    FString GetEffectiveBackground(EGoldenFruitLanguage Language) const;

    UFUNCTION(BlueprintPure, Category = "Dialogue")
    bool IsBusy() const { return ActiveRequest.IsValid(); }

    void CancelPendingQuestion();
    const UGoldenFruitLocalModelSubsystem* GetLocalModel() const;

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    FHttpRequestPtr ActiveRequest;
    uint32 NextRequestId = 0;

    void CompleteRequest(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSucceeded,
        uint32 RequestId, EGoldenFruitStage Stage, const TArray<FString>& AllowedIntents, bool bEnglish);
};
