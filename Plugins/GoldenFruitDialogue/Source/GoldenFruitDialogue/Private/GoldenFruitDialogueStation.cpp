#include "GoldenFruitDialogueStation.h"

#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GoldenFruitDialogueComponent.h"
#include "GoldenFruitLocalModelSubsystem.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GoldenFruitDialoguePanel"

class SGoldenFruitDialoguePanel : public SCompoundWidget
{
    struct FChoice
    {
        FText Chinese;
        FText English;
    };
    using FChoicePtr = TSharedPtr<FChoice>;

public:
    SLATE_BEGIN_ARGS(SGoldenFruitDialoguePanel) {}
        SLATE_ARGUMENT(TWeakObjectPtr<AGoldenFruitDialogueStation>, Station)
    SLATE_END_ARGS()

    void Construct(const FArguments& Arguments)
    {
        Station = Arguments._Station;
        Stages = {
            MakeShared<FChoice>(FChoice{LOCTEXT("GateClosed", "闸门关闭"), LOCTEXT("GateClosedEnglish", "Gate closed")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("GateOpen", "闸门已开"), LOCTEXT("GateOpenEnglish", "Gate open")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("AtTree", "柚子树下"), LOCTEXT("AtTreeEnglish", "At the pomelo tree")})
        };
        Attitudes = {
            MakeShared<FChoice>(FChoice{LOCTEXT("Neutral", "中立"), LOCTEXT("NeutralEnglish", "Neutral")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("Friendly", "友好"), LOCTEXT("FriendlyEnglish", "Friendly")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("Cold", "冷淡"), LOCTEXT("ColdEnglish", "Cold")})
        };
        SelectedStage = Stages[0];
        SelectedAttitude = Attitudes[0];

        const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
        const FLinearColor PanelColor = FLinearColor(FColor::FromHex(TEXT("1B201FFA")));
        const FLinearColor Accent = FLinearColor(FColor::FromHex(TEXT("FFD58AFF")));
        const FLinearColor Muted = FLinearColor(FColor::FromHex(TEXT("BCC5BCFF")));

        ChildSlot
        [
            SNew(SOverlay)
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(28.0f)
            [
                SNew(SBorder)
                .BorderImage(Brush).BorderBackgroundColor(PanelColor).Padding(FMargin(12, 8))
                .Visibility_Lambda([this] { return bOpen ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
                [
                    SNew(STextBlock)
                    .Text_Lambda([this]
                    {
                        return TextFor(LOCTEXT("Prompt", "Tab  与精灵交谈"), LOCTEXT("PromptEnglish", "Tab  Talk to the spirit"));
                    })
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                    .ColorAndOpacity(Accent)
                ]
            ]
            + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(28.0f)
            [
                SNew(SBox).WidthOverride(480)
                .Visibility_Lambda([this] { return bOpen ? EVisibility::Visible : EVisibility::Collapsed; })
                [
                    SNew(SBorder)
                    .BorderImage(Brush).BorderBackgroundColor(PanelColor).Padding(FMargin(22, 18))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [
                                SNew(STextBlock)
                                .Text_Lambda([this]
                                {
                                    return TextFor(LOCTEXT("Title", "问精灵"), LOCTEXT("TitleEnglish", "Ask the spirit"));
                                })
                                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
                                .ColorAndOpacity(Accent)
                            ]
                            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                            [
                                SNew(SButton)
                                .Text_Lambda([this]
                                {
                                    return TextFor(LOCTEXT("SwitchToEnglish", "English"), LOCTEXT("SwitchToChinese", "中文"));
                                })
                                .IsEnabled_Lambda([this] { return !bBusy; })
                                .OnClicked(this, &SGoldenFruitDialoguePanel::SwitchLanguage)
                            ]
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                SNew(SButton)
                                .Text_Lambda([this]
                                {
                                    return TextFor(LOCTEXT("Close", "关闭 · Esc"), LOCTEXT("CloseEnglish", "Close · Esc"));
                                })
                                .OnClicked(this, &SGoldenFruitDialoguePanel::Close)
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                                [
                                    SNew(STextBlock).ColorAndOpacity(Muted)
                                    .Text_Lambda([this]
                                    {
                                        return TextFor(LOCTEXT("Stage", "关卡阶段"), LOCTEXT("StageEnglish", "Level stage"));
                                    })
                                ]
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(SComboBox<FChoicePtr>)
                                    .OptionsSource(&Stages).InitiallySelectedItem(SelectedStage)
                                    .IsEnabled_Lambda([this] { return !bBusy; })
                                    .OnGenerateWidget(this, &SGoldenFruitDialoguePanel::MakeOption)
                                    .OnSelectionChanged_Lambda([this](FChoicePtr Item, ESelectInfo::Type)
                                    {
                                        if (Item) { SelectedStage = Item; }
                                    })
                                    [ SNew(STextBlock).Text_Lambda([this] { return TextFor(SelectedStage->Chinese, SelectedStage->English); }) ]
                                ]
                            ]
                            + SHorizontalBox::Slot().FillWidth(1)
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                                [
                                    SNew(STextBlock).ColorAndOpacity(Muted)
                                    .Text_Lambda([this]
                                    {
                                        return TextFor(LOCTEXT("Attitude", "精灵态度"), LOCTEXT("AttitudeEnglish", "Spirit attitude"));
                                    })
                                ]
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(SComboBox<FChoicePtr>)
                                    .OptionsSource(&Attitudes).InitiallySelectedItem(SelectedAttitude)
                                    .IsEnabled_Lambda([this] { return !bBusy; })
                                    .OnGenerateWidget(this, &SGoldenFruitDialoguePanel::MakeOption)
                                    .OnSelectionChanged_Lambda([this](FChoicePtr Item, ESelectInfo::Type)
                                    {
                                        if (Item) { SelectedAttitude = Item; }
                                    })
                                    [ SNew(STextBlock).Text_Lambda([this] { return TextFor(SelectedAttitude->Chinese, SelectedAttitude->English); }) ]
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
                            [
                                SAssignNew(Question, SEditableTextBox)
                                .HintText_Lambda([this]
                                {
                                    return TextFor(LOCTEXT("Question", "输入问题，例如「我怎么过去？」"),
                                        LOCTEXT("QuestionEnglish", "Ask a question, e.g. How do I get through?"));
                                })
                                .MinDesiredWidth(180)
                                .OnTextCommitted(this, &SGoldenFruitDialoguePanel::OnQuestionCommitted)
                            ]
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                SNew(SButton)
                                .Text_Lambda([this]
                                {
                                    return TextFor(LOCTEXT("Submit", "提问"), LOCTEXT("SubmitEnglish", "Ask"));
                                })
                                .IsEnabled_Lambda([this] { return CanAsk(); })
                                .OnClicked(this, &SGoldenFruitDialoguePanel::Submit)
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .AutoWrapText(true)
                            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                            .Text_Lambda([this] { return Answer; })
                            .Visibility_Lambda([this] { return Answer.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock).AutoWrapText(true)
                            .Text_Lambda([this] { return GetVisibleStatus(); })
                            .ColorAndOpacity_Lambda([this, Muted]
                            {
                                const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel();
                                const bool bShowError = Model && !Model->IsReady() ? Model->HasFailed() : bError;
                                return FSlateColor(bShowError ? FLinearColor(FColor::FromHex(TEXT("FFB1A4FF"))) : Muted);
                            })
                            .Visibility_Lambda([this]
                            {
                                return GetVisibleStatus().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
                            })
                        ]
                    ]
                ]
            ]
        ];
    }

    void SetOpen(bool bInOpen) { bOpen = bInOpen; }
    TSharedPtr<SWidget> GetQuestionWidget() const { return Question; }

    void SetBusy(bool bInBusy)
    {
        bBusy = bInBusy;
        bError = false;
        Status = bBusy ? TextFor(LOCTEXT("Thinking", "精灵正在想……"),
            LOCTEXT("ThinkingEnglish", "The spirit is thinking…")) : FText::GetEmpty();
        if (bBusy) { Answer = FText::GetEmpty(); }
    }

    void SetAnswer(const FString& Reply)
    {
        Answer = FText::FromString(Reply);
    }

    void SetError(const FText& Error)
    {
        bError = true;
        Answer = FText::GetEmpty();
        Status = Error;
    }

    virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override
    {
        if (bOpen && KeyEvent.GetKey() == EKeys::Escape)
        {
            return Close();
        }
        return SCompoundWidget::OnPreviewKeyDown(Geometry, KeyEvent);
    }

private:
    TWeakObjectPtr<AGoldenFruitDialogueStation> Station;
    TArray<FChoicePtr> Stages;
    TArray<FChoicePtr> Attitudes;
    FChoicePtr SelectedStage;
    FChoicePtr SelectedAttitude;
    TSharedPtr<SEditableTextBox> Question;
    FText Answer;
    FText Status;
    EGoldenFruitLanguage Language = EGoldenFruitLanguage::Chinese;
    bool bOpen = false;
    bool bBusy = false;
    bool bError = false;

    const UGoldenFruitLocalModelSubsystem* GetLocalModel() const
    {
        const AGoldenFruitDialogueStation* Owner = Station.Get();
        return Owner ? Owner->Dialogue->GetLocalModel() : nullptr;
    }

    bool CanAsk() const
    {
        const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel();
        return !bBusy && (!Model || Model->IsReady());
    }

    FText GetVisibleStatus() const
    {
        if (const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel(); Model && !Model->IsReady())
        {
            return Model->GetStatusText(Language == EGoldenFruitLanguage::English);
        }
        return Status;
    }

    FText TextFor(const FText& Chinese, const FText& English) const
    {
        return Language == EGoldenFruitLanguage::English ? English : Chinese;
    }

    TSharedRef<SWidget> MakeOption(FChoicePtr Item)
    {
        return SNew(STextBlock).Text_Lambda([this, Item] { return TextFor(Item->Chinese, Item->English); });
    }

    FReply SwitchLanguage()
    {
        Language = Language == EGoldenFruitLanguage::English
            ? EGoldenFruitLanguage::Chinese : EGoldenFruitLanguage::English;
        Answer = FText::GetEmpty();
        Status = FText::GetEmpty();
        return FReply::Handled();
    }

    FReply Close()
    {
        if (AGoldenFruitDialogueStation* Owner = Station.Get())
        {
            Owner->SetDialogueOpen(false);
        }
        return FReply::Handled();
    }

    void OnQuestionCommitted(const FText& Text, ETextCommit::Type Commit)
    {
        if (Commit == ETextCommit::OnEnter && bOpen && CanAsk())
        {
            Submit();
        }
    }

    FReply Submit()
    {
        if (AGoldenFruitDialogueStation* Owner = Station.Get())
        {
            const EGoldenFruitStage Stage = static_cast<EGoldenFruitStage>(Stages.IndexOfByKey(SelectedStage));
            const EGoldenFruitAttitude Attitude = static_cast<EGoldenFruitAttitude>(Attitudes.IndexOfByKey(SelectedAttitude));
            Owner->Dialogue->SubmitQuestion(Question->GetText().ToString(), Stage, Attitude, Language);
        }
        return FReply::Handled();
    }
};

AGoldenFruitDialogueStation::AGoldenFruitDialogueStation()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Dialogue = CreateDefaultSubobject<UGoldenFruitDialogueComponent>(TEXT("Dialogue"));
}

void AGoldenFruitDialogueStation::BeginPlay()
{
    Super::BeginPlay();
    Dialogue->OnReply.AddDynamic(this, &AGoldenFruitDialogueStation::ShowReply);
    Dialogue->OnError.AddDynamic(this, &AGoldenFruitDialogueStation::ShowError);
    Dialogue->OnBusyChanged.AddDynamic(this, &AGoldenFruitDialogueStation::UpdateBusy);
    GetWorld()->GetTimerManager().SetTimerForNextTick(this, &AGoldenFruitDialogueStation::AttachPanel);
}

void AGoldenFruitDialogueStation::AttachPanel()
{
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    if (!Viewport || !Controller || !Controller->IsLocalController())
    {
        return;
    }

    Player = Controller;
    Panel = SNew(SGoldenFruitDialoguePanel).Station(this).Visibility(EVisibility::SelfHitTestInvisible);
    Viewport->AddViewportWidgetContent(Panel.ToSharedRef(), 20);
    EnableInput(Controller);
    InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AGoldenFruitDialogueStation::TogglePanel);
}

void AGoldenFruitDialogueStation::TogglePanel()
{
    SetDialogueOpen(!bDialogueOpen);
}

void AGoldenFruitDialogueStation::SetDialogueOpen(bool bOpen)
{
    APlayerController* Controller = Player.Get();
    if (!Panel || !Controller || bDialogueOpen == bOpen)
    {
        return;
    }

    bDialogueOpen = bOpen;
    Panel->SetOpen(bOpen);
    Controller->SetIgnoreMoveInput(bOpen);
    Controller->SetIgnoreLookInput(bOpen);
    if (bOpen)
    {
        bPreviousCursor = Controller->bShowMouseCursor;
        Controller->bShowMouseCursor = true;
        FInputModeGameAndUI Mode;
        Mode.SetWidgetToFocus(Panel->GetQuestionWidget())
            .SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock)
            .SetHideCursorDuringCapture(false);
        Controller->SetInputMode(Mode);
    }
    else
    {
        Controller->bShowMouseCursor = bPreviousCursor;
        Controller->SetInputMode(FInputModeGameOnly());
    }
}

void AGoldenFruitDialogueStation::ShowReply(const FString& Reply, const FString& Intent)
{
    if (Panel) { Panel->SetAnswer(Reply); }
}

void AGoldenFruitDialogueStation::ShowError(const FText& Message)
{
    if (Panel) { Panel->SetError(Message); }
}

void AGoldenFruitDialogueStation::UpdateBusy(bool bBusy)
{
    if (Panel) { Panel->SetBusy(bBusy); }
}

void AGoldenFruitDialogueStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    SetDialogueOpen(false);
    if (Panel)
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            Viewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
        }
        Panel.Reset();
    }
    Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE
