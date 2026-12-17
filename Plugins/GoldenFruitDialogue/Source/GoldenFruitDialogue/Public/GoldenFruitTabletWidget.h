#pragma once

#include "Blueprint/UserWidget.h"
#include "Types/SlateEnums.h"
#include "GoldenFruitTabletWidget.generated.h"

class AGoldenFruitDialogueStation;
class UBorder;
class UButton;
class UEditableTextBox;
class UHorizontalBox;
class UImage;
class UScrollBox;
class UTextBlock;

// Layout and styling live in WBP_TranslationPad; this class connects its named controls to gameplay.
UCLASS(Abstract, Blueprintable)
class GOLDENFRUITDIALOGUE_API UGoldenFruitTabletWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UGoldenFruitTabletWidget(const FObjectInitializer& ObjectInitializer);
    void InitializeForStation(AGoldenFruitDialogueStation* InStation);
    void SetOpen(bool bInOpen);
    void FocusQuestion();
    bool HasInputFocus() const;
    bool UsesEnglish() const { return bEnglish; }
    void SetAnswer(const FString& Reply, bool bFromPlatform = false);
    void StartPlatformTranslation();
    void SetBusy(bool bInBusy);
    void SetError(const FText& Message);
    void ClearInputStatus();
    bool SubmitTranscript(const FString& Text, bool bTranscriptEnglish);
    bool GetLanguageButtonBounds(FBox2D& Bounds) const;

    UFUNCTION() void SwitchLanguage();

protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeConstruct() override;
    virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;

    UPROPERTY(EditDefaultsOnly, Category = "Tablet|Text", meta = (MultiLine = true))
    FText ChineseOpeningText;

    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> ReplyText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> StatusText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> HintText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> LanguageText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> VoiceStatusText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UEditableTextBox> QuestionInput;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> SendButton;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> LanguageButton;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UImage> LoadingImage;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UHorizontalBox> InputRow;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> VoiceBar;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UScrollBox> ReplyScroll;

private:
    TWeakObjectPtr<AGoldenFruitDialogueStation> Station;
    bool bEnglish = true;
    bool bOpen = false;
    bool bBusy = false;
    bool bPlatformTranslating = false;
    bool bShowingPlatformAnswer = false;
    bool bError = false;
    bool bVoiceRequest = false;
    bool bHasDialogueResult = false;
    float LoadingAngle = 0;
    FText EnglishOpeningText;
    FText InputStatus;

    bool CanAsk() const;
    void ApplyDialogueLanguage(bool bInEnglish);
    FText GetStatus() const;
    void Refresh();
    UFUNCTION() void SubmitTyped();
    UFUNCTION() void CommitQuestion(const FText& Text, ETextCommit::Type Commit);
};
