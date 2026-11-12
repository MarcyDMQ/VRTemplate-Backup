#pragma once

#include "GameFramework/Actor.h"
#include "GoldenFruitDialogueStation.generated.h"

class APlayerController;
class SGoldenFruitDialoguePanel;
class UGoldenFruitDialogueComponent;

UCLASS()
class GOLDENFRUITDIALOGUE_API AGoldenFruitDialogueStation : public AActor
{
    GENERATED_BODY()

public:
    AGoldenFruitDialogueStation();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dialogue")
    TObjectPtr<UGoldenFruitDialogueComponent> Dialogue;

    UFUNCTION(BlueprintCallable, Category = "Dialogue")
    void SetDialogueOpen(bool bOpen);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    TWeakObjectPtr<APlayerController> Player;
    TSharedPtr<SGoldenFruitDialoguePanel> Panel;
    bool bDialogueOpen = false;
    bool bPreviousCursor = false;

    void AttachPanel();
    void TogglePanel();

    UFUNCTION()
    void ShowReply(const FString& Reply, const FString& Intent);

    UFUNCTION()
    void ShowError(const FText& Message);

    UFUNCTION()
    void UpdateBusy(bool bBusy);
};
