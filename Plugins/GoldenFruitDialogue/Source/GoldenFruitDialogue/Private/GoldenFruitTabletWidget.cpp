#include "GoldenFruitTabletWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "GoldenFruitDialogueStation.h"
#include "GoldenFruitLocalModelSubsystem.h"
#include "GoldenFruitSpeechSubsystem.h"
#include "GoldenFruitVRCharacter.h"
#include "Widgets/Input/SEditableTextBox.h"

#define LOCTEXT_NAMESPACE "GoldenFruitTranslationPad"

UGoldenFruitTabletWidget::UGoldenFruitTabletWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    ChineseOpeningText = LOCTEXT("Waiting", "等待精灵的讯息。");
#if WITH_EDITORONLY_DATA
    DesignTimeSize = FVector2D(720, 1200);
    DesignSizeMode = EDesignPreviewSizeMode::Custom;
#endif
}

void UGoldenFruitTabletWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    if (ReplyText) { EnglishOpeningText = ReplyText->GetText(); }
}

void UGoldenFruitTabletWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (SendButton) { SendButton->OnClicked.AddUniqueDynamic(this, &UGoldenFruitTabletWidget::SubmitTyped); }
    if (LanguageButton) { LanguageButton->OnClicked.AddUniqueDynamic(this, &UGoldenFruitTabletWidget::SwitchLanguage); }
    if (QuestionInput) { QuestionInput->OnTextCommitted.AddUniqueDynamic(this, &UGoldenFruitTabletWidget::CommitQuestion); }
    Refresh();
}

void UGoldenFruitTabletWidget::InitializeForStation(AGoldenFruitDialogueStation* InStation)
{
    Station = InStation;
    if (auto* Game = InStation ? InStation->GetGameInstance<UGoldenFruitGameInstance>() : nullptr)
    {
        Game->OnDialogueLanguageChanged.AddUObject(this, &UGoldenFruitTabletWidget::ApplyDialogueLanguage);
        ApplyDialogueLanguage(Game->UsesEnglishDialogue());
    }
    else
    {
        Refresh();
    }
}

void UGoldenFruitTabletWidget::SetOpen(bool bInOpen) { bOpen = bInOpen; Refresh(); }

void UGoldenFruitTabletWidget::FocusQuestion()
{
    if (!QuestionInput || !bOpen) { return; }
    QuestionInput->SetKeyboardFocus();
    const TSharedRef<SEditableTextBox> Editable = StaticCastSharedRef<SEditableTextBox>(QuestionInput->TakeWidget());
    FSlateApplication::Get().SetKeyboardFocus(Editable, EFocusCause::SetDirectly);
    Editable->EnableTextInputMethodContext();
}

bool UGoldenFruitTabletWidget::HasInputFocus() const
{
    const TSharedPtr<SWidget> Widget = GetCachedWidget();
    return Widget && (Widget->HasAnyUserFocus().IsSet() || Widget->HasFocusedDescendants());
}

void UGoldenFruitTabletWidget::SetAnswer(const FString& Reply, bool bFromPlatform)
{
    bHasDialogueResult = true;
    bShowingPlatformAnswer = bFromPlatform;
    if (bFromPlatform) { bPlatformTranslating = false; }
    if (ReplyText)
    {
        ReplyText->SetText(FText::FromString(Reply));
        if (AGoldenFruitVRCharacter* VRPlayer = GetOwningPlayerPawn<AGoldenFruitVRCharacter>(); VRPlayer && !Reply.IsEmpty())
        {
            VRPlayer->PlayDialogueHaptic();
        }
    }
    if (ReplyScroll) { ReplyScroll->ScrollToStart(); }
    bError = false;
    InputStatus = FText::GetEmpty();
    bVoiceRequest = false;
    Refresh();
}

void UGoldenFruitTabletWidget::StartPlatformTranslation()
{
    bPlatformTranslating = true;
    Refresh();
}

void UGoldenFruitTabletWidget::SetBusy(bool bInBusy)
{
    bBusy = bInBusy;
    if (!bBusy) { bVoiceRequest = false; }
    bError = false;
    InputStatus = FText::GetEmpty();
    Refresh();
}

void UGoldenFruitTabletWidget::SetError(const FText& Message)
{
    bError = true;
    bVoiceRequest = false;
    InputStatus = Message;
    Refresh();
}

void UGoldenFruitTabletWidget::ClearInputStatus() { bError = false; InputStatus = FText::GetEmpty(); Refresh(); }

bool UGoldenFruitTabletWidget::CanAsk() const
{
    const AGoldenFruitDialogueStation* Owner = Station.Get();
    if (!Owner || bBusy || Owner->IsPlatformDialoguePlaying() || (Owner->Speech && Owner->Speech->IsBusy()))
    {
        return false;
    }
    const UGoldenFruitLocalModelSubsystem* Model = Owner->Dialogue->GetLocalModel();
    return !Model || Model->IsReady();
}

void UGoldenFruitTabletWidget::SubmitTyped()
{
    AGoldenFruitDialogueStation* Owner = Station.Get();
    if (!bOpen || !QuestionInput || !CanAsk() || !Owner) { return; }
    bVoiceRequest = false;
    if (Owner->Dialogue->SubmitQuestion(QuestionInput->GetText().ToString(), Owner->CurrentStage, Owner->DialogueAttitude,
        bEnglish ? EGoldenFruitLanguage::English : EGoldenFruitLanguage::Chinese)) { QuestionInput->SetText(FText::GetEmpty()); }
    FocusQuestion();
}

void UGoldenFruitTabletWidget::CommitQuestion(const FText& Text, ETextCommit::Type Commit)
{
    if (Commit == ETextCommit::OnEnter) { SubmitTyped(); }
}

bool UGoldenFruitTabletWidget::SubmitTranscript(const FString& Text, bool bTranscriptEnglish)
{
    if (AGoldenFruitDialogueStation* Owner = Station.Get())
    {
        bVoiceRequest = true;
        const bool bSent = Owner->Dialogue->SubmitQuestion(Text, Owner->CurrentStage, Owner->DialogueAttitude,
            bTranscriptEnglish ? EGoldenFruitLanguage::English : EGoldenFruitLanguage::Chinese);
        if (!bSent) { bVoiceRequest = false; }
        return bSent;
    }
    return false;
}

bool UGoldenFruitTabletWidget::GetLanguageButtonBounds(FBox2D& Bounds) const
{
    if (!LanguageButton || !LanguageButton->IsVisible())
    {
        return false;
    }
    const FGeometry& Root = GetCachedGeometry();
    const FGeometry& Button = LanguageButton->GetCachedGeometry();
    const FVector2D Size = Button.GetLocalSize();
    if (Size.X <= 0.0 || Size.Y <= 0.0)
    {
        return false;
    }

    Bounds = FBox2D(ForceInit);
    for (const FVector2D& Corner : {FVector2D::ZeroVector, FVector2D(Size.X, 0.0), FVector2D(0.0, Size.Y), Size})
    {
        Bounds += Root.AbsoluteToLocal(Button.LocalToAbsolute(Corner));
    }
    return Bounds.bIsValid;
}

void UGoldenFruitTabletWidget::SwitchLanguage()
{
    const AGoldenFruitDialogueStation* Owner = Station.Get();
    if (bBusy || (Owner && (Owner->IsPlatformDialoguePlaying() || (Owner->Speech && Owner->Speech->IsBusy()))))
    {
        return;
    }
    if (auto* Game = Owner ? Owner->GetGameInstance<UGoldenFruitGameInstance>() : nullptr)
    {
        Game->ToggleDialogueLanguage();
    }
    else
    {
        ApplyDialogueLanguage(!bEnglish);
    }
    FocusQuestion();
}

void UGoldenFruitTabletWidget::ApplyDialogueLanguage(bool bInEnglish)
{
    bEnglish = bInEnglish;
    if (ReplyText && !bHasDialogueResult) { ReplyText->SetText(bEnglish ? EnglishOpeningText : ChineseOpeningText); }
    Refresh();
}

FText UGoldenFruitTabletWidget::GetStatus() const
{
    if (bPlatformTranslating)
    {
        return bEnglish ? LOCTEXT("TranslatingEn", "Translating...") : LOCTEXT("Translating", "翻译中……");
    }
    if (const AGoldenFruitDialogueStation* Owner = Station.Get())
    {
        const UGoldenFruitLocalModelSubsystem* Model = Owner->Dialogue->GetLocalModel();
        if (Model && !Model->IsReady() && !bShowingPlatformAnswer) { return Model->GetStatusText(bEnglish); }
        if (bBusy) { return bEnglish ? LOCTEXT("TranslatingEn", "Translating...") : LOCTEXT("Translating", "翻译中……"); }
        if (Owner->Speech && (Owner->Speech->IsBusy() || (!bOpen && Owner->Speech->GetState() != EGoldenFruitSpeechState::Ready)))
        {
            return Owner->Speech->GetStatusText(bEnglish);
        }
    }
    return InputStatus;
}

void UGoldenFruitTabletWidget::Refresh()
{
    const AGoldenFruitDialogueStation* Owner = Station.Get();
    const UGoldenFruitSpeechSubsystem* Speech = Owner ? Owner->Speech.Get() : nullptr;
    const bool bRecording = Speech && Speech->GetState() == EGoldenFruitSpeechState::Recording;
    const bool bRecognizing = Speech && Speech->GetState() == EGoldenFruitSpeechState::Recognizing;
    const UGoldenFruitLocalModelSubsystem* Model = Owner ? Owner->Dialogue->GetLocalModel() : nullptr;
    const bool bLoading = Model && !Model->IsReady() && !Model->HasFailed();
    const bool bWorking = bBusy || bRecognizing || bPlatformTranslating || (bLoading && !bShowingPlatformAnswer);
    const bool bVoice = bRecording || bRecognizing || (bVoiceRequest && bBusy);
    if (TitleText) { TitleText->SetText(bEnglish ? LOCTEXT("TitleEn", "Translation Pad") : LOCTEXT("Title", "翻译平板")); }
    if (LanguageText) { LanguageText->SetText(bEnglish ? LOCTEXT("ToChinese", "中文") : LOCTEXT("ToEnglish", "EN")); }
    if (LanguageButton)
    {
        const bool bPlatformPlaying = Owner && Owner->IsPlatformDialoguePlaying();
        LanguageButton->SetIsEnabled(!bBusy && !bPlatformPlaying && !(Speech && Speech->IsBusy()));
    }
    if (HintText)
    {
        HintText->SetText(bOpen
            ? (bEnglish ? LOCTEXT("TypingEn", "Enter send  ·  Esc return  ·  Hold LT to speak") : LOCTEXT("Typing", "Enter 发送  ·  Esc 返回  ·  按住左扳机说话"))
            : (bEnglish ? LOCTEXT("PassiveEn", "V type  ·  hold LT/left trigger to speak") : LOCTEXT("Passive", "V 打字  ·  按住 LT / 左扳机说话")));
    }
    if (ReplyScroll) { ReplyScroll->SetVisibility(bWorking ? ESlateVisibility::Collapsed : ESlateVisibility::Visible); }
    if (LoadingImage) { LoadingImage->SetVisibility(bWorking ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
    if (InputRow) { InputRow->SetVisibility(bVoice ? ESlateVisibility::Collapsed : ESlateVisibility::Visible); }
    if (VoiceBar) { VoiceBar->SetVisibility(bVoice ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
    if (VoiceStatusText) { VoiceStatusText->SetText(bRecording ? (bEnglish ? LOCTEXT("RecordingEn", "Listening...") : LOCTEXT("Recording", "正在聆听……")) : FText::GetEmpty()); }
    if (QuestionInput)
    {
        QuestionInput->SetIsReadOnly(!bOpen);
        QuestionInput->SetHintText(bOpen
            ? (bEnglish ? LOCTEXT("InputEn", "Type your question...") : LOCTEXT("Input", "输入你想说的话……"))
            : (bEnglish ? LOCTEXT("EnterEn", "V to type") : LOCTEXT("Enter", "按 V 打字")));
    }
    if (SendButton) { SendButton->SetIsEnabled(bOpen && CanAsk()); }
    if (StatusText)
    {
        const FText Status = GetStatus();
        StatusText->SetText(Status);
        StatusText->SetVisibility(Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
        StatusText->SetColorAndOpacity(FSlateColor(bError || (Model && Model->HasFailed())
            ? FLinearColor(1.0f,0.4f,0.35f) : FLinearColor(0.21f,0.63f,0.63f)));
    }
}

void UGoldenFruitTabletWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
    Super::NativeTick(Geometry, DeltaSeconds);
    if (!Station.IsValid()) { return; }
    Refresh();
    if (LoadingImage && LoadingImage->GetVisibility() != ESlateVisibility::Collapsed)
    {
        LoadingAngle = FMath::Fmod(LoadingAngle + DeltaSeconds * 180.0f, 360.0f);
        LoadingImage->SetRenderTransformAngle(LoadingAngle);
    }
}

#undef LOCTEXT_NAMESPACE
