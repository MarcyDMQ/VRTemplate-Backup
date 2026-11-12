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
    AtTree
};

UENUM(BlueprintType)
enum class EGoldenFruitAttitude : uint8
{
    Neutral,
    Friendly,
    Cold
};

UENUM(BlueprintType)
enum class EGoldenFruitLanguage : uint8
{
    Chinese,
    English
};

UCLASS(BlueprintType)
class GOLDENFRUITDIALOGUE_API UGoldenFruitSpiritProfile : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character", meta = (MultiLine = true))
    FString Background = TEXT("你是一只迷路的小精灵。你在下层闸门前等待，因为闸门关着，")
        TEXT("需要面前的玩家去上层平台拉开关。树上只有一颗黄金柚子，")
        TEXT("它熟悉的气味能让你辨认出回家的方向，所以你想借它找到回家的路。");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character", meta = (MultiLine = true))
    FString EnglishBackground = TEXT("You are a small, lost spirit waiting below at a closed gate. ")
        TEXT("The player needs to pull the switch on the upper platform to open it. ")
        TEXT("A single golden pomelo grows on the tree. Its familiar scent helps you find your way home.");
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGoldenFruitReply, const FString&, Reply, const FString&, Intent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGoldenFruitError, const FText&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGoldenFruitBusyChanged, bool, bBusy);

UCLASS(ClassGroup = (GoldenFruit), meta = (BlueprintSpawnableComponent))
class GOLDENFRUITDIALOGUE_API UGoldenFruitDialogueComponent : public UActorComponent
{
    GENERATED_BODY()

public:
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
        EGoldenFruitLanguage Language = EGoldenFruitLanguage::Chinese);

    UFUNCTION(BlueprintPure, Category = "Dialogue")
    bool IsBusy() const { return ActiveRequest.IsValid(); }

    const UGoldenFruitLocalModelSubsystem* GetLocalModel() const;

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    FHttpRequestPtr ActiveRequest;
    uint32 NextRequestId = 0;

    void CompleteRequest(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSucceeded,
        uint32 RequestId, const TArray<FString>& AllowedIntents, bool bEnglish);
};
